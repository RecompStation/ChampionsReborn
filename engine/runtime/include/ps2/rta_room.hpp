#pragma once
#include <string>
#include <atomic>
#include <mutex>
#include <deque>
#include <cstdint>
#include <vector>
#include <cstring>
#include <cstdlib>
namespace ps2 {
struct Cpu;
bool commit_active_world();

namespace room {
inline std::atomic<unsigned> effectCount{0};
inline std::atomic<unsigned> copyRoomCode{0};
inline std::atomic<unsigned> deadPads{0};
// Frame plus one. Only the game thread decides whether to pause.
inline std::atomic<std::uint64_t> disconnectFrame{0};
inline bool takeSoloDisconnect(std::uint64_t now, bool solo) {
    auto when=disconnectFrame.exchange(0);
    return solo && when && now-(when-1)<=3;
}
// ABGR colours indexed by logical room seat, even when the HUD puts the local hero first.
inline constexpr unsigned seatColors[]={0x80394bff,0x8030df42,0x8022eaff,0x80ff6040,0x80efe059,0x80bd00df,0x80002eff,0x80eee8ee};
inline std::atomic<bool> enteringAddress{false};
inline std::atomic<const char*> roomNotice{nullptr};
inline std::atomic<unsigned> pastedIP{0};
bool supportsCampaign();
bool chooseSpecialization(unsigned hero,unsigned slot);
bool openCampaignBrowser();
bool validCampaign(const std::string &data);
inline std::string campaign;
inline std::string worldDefeats;
enum Phase { idle, waiting, connecting, approve, aligning, playing, failed, checkingStart, needTrust, transferring, staging };
Phase phase();
unsigned campaignProgress();
std::string address();
inline std::atomic<bool> enteringCode{false};
// SDL produces text on the window thread. Consume edits in order on the game thread.
struct TextKeys {
    std::mutex lock;
    std::deque<unsigned> pending;
    void push(unsigned key){
        std::lock_guard guard(lock);
        if(pending.size()<64)pending.push_back(key);
    }
    unsigned take(){
        std::lock_guard guard(lock);
        if(pending.empty())return 0;
        auto key=pending.front();pending.pop_front();return key;
    }
    void clear(){std::lock_guard guard(lock);pending.clear();}
};
// One draft crosses from SDL to the game thread. Only the original
// online frame loop may open this mailbox and run the disc's chat writer.
struct OnlineChat {
    static constexpr unsigned limit=121;
    static bool allowed(unsigned c){return c>=32 && c<=126 && c!='%';}
    std::atomic<bool> available{false};
    std::mutex lock;
    std::string pending;
    // The disc chat renderer indexes just four hero records. Keep the
    // shared physical slot out of its name lookup in expanded sessions.
    static constexpr unsigned offline=8;
    std::atomic<unsigned> local{offline};
    struct Line {
        unsigned seat;
        std::string name,text;
        bool empty()const{return text.empty();}
    };
    std::deque<Line> received;
    std::string heroes[8];
    void start(unsigned seat,const unsigned char (&names)[8][15]){
        if(local==seat)return;
        std::lock_guard guard(lock);
        for(unsigned i=0;i<8;++i){
            heroes[i].clear();
            for(unsigned char c:names[i]){
                if(!c)break;
                heroes[i]+=allowed(c)?char(c):'?';
            }
        }
        local=seat;
    }
    void receive(unsigned seat,const unsigned char* text,unsigned n){
        if(seat>=offline || !n || n>limit)return;
        std::lock_guard guard(lock);
        if(received.size()>=32)received.pop_front();
        received.push_back({seat,heroes[seat].empty()?"P"+std::to_string(seat+1):heroes[seat],std::string(reinterpret_cast<const char*>(text),n)});
    }
    Line nextLine(){
        std::lock_guard guard(lock);
        if(received.empty())return {};
        auto line=std::move(received.front());
        received.pop_front();
        return line;
    }
    std::atomic<unsigned> session{0};
    void disable(bool endSession=true){
        std::lock_guard guard(lock);
        available=false;
        // Enter has already closed the SDL draft. Keep it until a free
        // command frame, even across a temporary travel interruption.
        if(endSession){local=offline;++session;received.clear();pending.clear();}
    }
    bool submit(const std::string &text){return submit(text,session.load());}
    bool submit(const std::string &text,unsigned draftSession){
        if(text.size()>limit || text.find_first_not_of(' ')==std::string::npos)return false;
        for(unsigned char c:text)if(!allowed(c))return false;
        std::lock_guard guard(lock);
        if(!available || draftSession!=session || !pending.empty())return false;
        pending=text;
        return true;
    }
    std::string take(){
        std::lock_guard guard(lock);
        std::string text;
        text.swap(pending);
        return text;
    }
    // P5-P8 share the fourth physical slot but each sends on a distinct
    // authenticated input stream. Encode the disc command without using
    // the resident player's keyboard draft or producer ring.
    bool packExtra(unsigned channel,unsigned char (&tail)[limit+9]){
        if(!available || channel>=16 || tail[0] || tail[1])return false;
        auto text=take();
        if(text.empty())return false;
        const auto n=text.size();
        tail[1]=n+7;
        tail[2]=channel;
        tail[3]=n+5;
        tail[4]=n;
        tail[5]=255;
        tail[6]=3;
        std::memcpy(tail+7,text.data(),n);
        tail[7+n]=tail[8+n]=0;
        return true;
    }
};
inline OnlineChat onlineChat;
// Last main-menu draw, plus one so zero means never drawn.
inline std::atomic<unsigned long long> titleFrame{0};
inline bool drewPause=false;
inline TextKeys codeKeys, nameKeys, profileKeys;
inline std::atomic<bool> editingProfile{false}, captureChat{false}, resetChat{false};
inline std::atomic<int> chatButton{-1}, changedFull{-1}, changedScale{-1};
inline std::mutex chatLabelLock;
inline std::string chatLabel;
inline std::string profileName="Player", lobbyNames[8];
inline bool profileChar(unsigned c){
    return (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c==' ' || c=='_' || c=='-';
}
inline bool validCode(unsigned n){return (n>=1000 && n<=9999) || (n>=10000000 && n<=99999999);}

inline std::atomic<int> naming{-1};
inline unsigned long long lastNameFrame=0;
inline std::deque<unsigned> syncedNames;
inline bool nameChar(unsigned c){
    return c==8 || c==13 || c==32 || (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c==39 || c=='-';
}
inline void expireName(unsigned long long frame){
    if(naming>=0 && frame-lastNameFrame>3){
        naming=-1;nameKeys.clear();syncedNames.clear();
    }
}
// Encode one edit as a tagged sample so all online peers edit the same name.
inline void sendName(unsigned char *sample){
    if(naming<0)return;
    if(unsigned c=nameKeys.take()){
        std::memcpy(sample,"RTANAM",6);
        sample[6]=static_cast<unsigned char>(naming.load());
        sample[7]=static_cast<unsigned char>(c);
    }
}
inline void receiveName(unsigned char *sample,unsigned seat){
    if(std::memcmp(sample,"RTANAM",6)!=0)return;
    if(naming==int(seat) && sample[6]==seat && nameChar(sample[7]) && syncedNames.size()<64)
        syncedNames.push_back(sample[7]);
    const unsigned char neutral[]={0,0,128,128,128,128,255,255};
    std::memcpy(sample,neutral,8);
}
struct Lobby {
    unsigned relayCapacity=0, lobbyWidth=4, maxPlayers=0, requestLimit=0;
    bool active=false, creating=false, importing=false, committed=false, locked=false;
    unsigned mode=0, newDifficulty=1;
    unsigned con=0,conStatus=0;
    unsigned conProtocol()const{
        auto profile=std::getenv("RTA_CON_PROFILE");
        auto protocol=std::getenv("RTA_CON_ONLINE");
        if(!profile || !protocol || std::strcmp(protocol,"native-v2"))return 0;
        // 201 shares one simulation. Legacy edition-specific sessions use 197/199.
        return (!std::strcmp(profile,"con-us") || !std::strcmp(profile,"con-eu")) ? 201 : 0;
    }
    // Launcher response for a host-only start (0 idle, 1 awaiting server, 2 offer local play).
    unsigned soloStart=0;
    // Optional display names, separate from the gameplay readiness snapshot.
    bool nameBridge=false;
    unsigned char heroNames[8][15]{};
    unsigned unlocked() const;
    bool campaignReady() const;
    unsigned char cards[8][7]{};
    std::string character;
    bool ready() const;
    bool select(std::string record);
    bool create();
    bool openImport();
    bool finishCreation(bool cancelled);
    bool launch();
};
inline Lobby lobbyState;
void stage(bool start);
void openRoom(unsigned players,unsigned code,bool lobby=false);
unsigned size();
unsigned joined();
unsigned seat();
const unsigned char* statisticsHero(unsigned seat);
void sampleStatistics(bool gameplay);
unsigned retainedSlot(unsigned fallback);
bool guestReturning();

// Only the local owner may publish a checkpoint. A failed room remains
// protected until the title menu.
struct SaveAccess {
    bool network=false, permitted=false, authoritative=false;
    bool recovering=false, interrupted=false;
    unsigned local=0, players=0, owner=~0u;
    unsigned revision=0, browser=0;
    // The original online browser sees physical pads 0..3. Capture the
    // logical owner separately so P4 and an extra player never alias.
    unsigned nativeOwner=0, nativeEpoch=0; // one based, zero for legacy sessions
    bool nativeBound=false;
    bool (*commitNative)()=nullptr;
    bool stagedSave() const {return network && (authoritative || nativeOwner);}
    // Character checks run every 300 inputs and the launcher may return
    // the previous interval's result. Discard that first response after
    // a roster change. Only a fresh match from all survivors can unlock
    // new writes, independently of the per-frame authority repair gate.
    unsigned survivorChecks=0;
    void guestLost(){
        if(!stagedSave())return;
        survivorChecks=2;
        if(permitted)interrupted=true;
        permitted=nativeBound=false;
    }
    bool survivorCheck(bool matched){
        if(!survivorChecks)return false;
        if(survivorChecks==2){--survivorChecks;return false;}
        if(!matched)return false;
        survivorChecks=0;
        return true;
    }
    void setRecovering(bool active){
        recovering=active;
        // A whole refresh may start and finish between two card commands.
        // Never publish just the suffix of an interrupted overwrite.
        if(active && stagedSave() && permitted)interrupted=true;
    }
    void resetBrowser(){
        owner=~0u; browser=0;
        permitted=interrupted=false;
        nativeBound=false;
        commitNative=nullptr;
        ++revision;
    }
    void enter(unsigned slot,unsigned count,unsigned logicalOwner=0){
        network=true; authoritative=recovering=false; local=slot; players=count; resetBrowser();
        survivorChecks=0;
        nativeOwner=logicalOwner;
        nativeEpoch=revision;
    }
    void leave(){
        network=false; authoritative=recovering=false; nativeOwner=survivorChecks=0; resetBrowser();
    }
    void open(unsigned slot,unsigned address=0){
        resetBrowser();
        browser=address;
        if(network && slot<players)owner=slot;
    }
    bool watching() const { return network && (owner>=players || owner!=local); }
    void confirm(unsigned slot){
        permitted=network && !watching() && slot==owner;
        if(permitted && stagedSave() && (recovering || survivorChecks))interrupted=true;
    }
    bool temporary() const {return network && (recovering || survivorChecks || interrupted || !permitted || (nativeOwner && !nativeBound));}
};
inline SaveAccess saveAccess;
void requestPartyCheckpoint();
bool guestCheckpointRequested();

// Mode 3 runs only on its owner's machine. Broadcast the outcome on the
// synchronized pad timeline, never a slot number or a card image.
inline std::atomic<bool> waitingForSave{false};
enum class NativeStatus { off, fallback, ready, applied, skipped };
inline std::atomic<NativeStatus> nativeStatus{NativeStatus::off};
inline std::atomic<unsigned> nativeEvents{0};
bool combatExperience(Cpu &cpu);
void enemyUpdate(Cpu &cpu);
void enemyVerdict(Cpu &cpu);
void playerVerdict(Cpu &cpu);
void playerHealing(Cpu &cpu,bool potion);
void enemyTarget(Cpu &cpu);
namespace lifecycle {
void created(unsigned);
void destroyed(unsigned);
void reset();
void beginFactory(Cpu&);
void endFactory(Cpu&);
}
namespace scriptDecision {
bool open(Cpu&);
void advance(Cpu&);
void extraSkip();
void skip();
bool finishScene();
}
namespace worldDecision {
void spawn(Cpu&);
void action(Cpu&);
void roll(Cpu&);
void item(Cpu&, unsigned site);
bool target(Cpu&);
}
void enemyDamage(Cpu &cpu);
void enemyCredit(Cpu &cpu);
bool extraKillerSkill(Cpu &cpu);
bool extraPartyExperience(Cpu &cpu);
bool extraProximity(Cpu &cpu);
bool extraActivation(Cpu &cpu);
void extraSharedPickup(Cpu &cpu);
void extraGoldDelivery(Cpu &cpu);
void playerDamage(Cpu &cpu);
void playerHealth(Cpu &cpu);
bool extraPlayerUpdate(Cpu &cpu,unsigned depth);
void extraPlayerReturn(Cpu &cpu);
void extraPartySurvivors(Cpu &cpu);
void extraPartyRestore(Cpu &cpu);
void extraCheckpointRange(Cpu &cpu);
bool extraCheckpointRevive(Cpu &cpu);
void extraGateEffects(Cpu &cpu);
void extraGateTravel(bool returning);
bool extraCutsceneActor(Cpu &cpu,bool finishing);
bool nextEquipmentRace(Cpu &cpu);
unsigned extraRaceAssets(Cpu &cpu,bool finish);
bool directLoot(Cpu &cpu);
bool placedReplay(Cpu &cpu);
void placedConstruct(Cpu &cpu);
void forgetItem(unsigned object);
void discCheckpoint(unsigned object);
void campaignComplete();
void beginDiscCallbacks();
void endDiscCallbacks();
void beginDiscMenuPoll(bool inventory);
void endDiscMenuPoll();
void beginDiscBrowser();
void serializeExtraOwner(unsigned dest);
unsigned markerSeat(unsigned actor);
void captureExtraCheckpoint();
void beginExtraGate(Cpu &cpu);
void endExtraGate();
void endDiscBrowser();
inline bool discBrowserActive=false;
void collectDiscFrame();
bool startDiscFrame(Cpu &cpu);
bool presentDiscFrame(Cpu &cpu);
void finishDiscFrame();
bool inDiscLoop();
bool skipDiscPrediction();
#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))
bool mapOwner(unsigned slot);
unsigned mapInput(unsigned original,unsigned index);
unsigned localCameraAxis(unsigned original,unsigned axis);
bool hudWeight(unsigned panel,float& carried,float& limit);
#else
inline bool mapOwner(unsigned){return true;}
inline unsigned mapInput(unsigned original,unsigned){return original;}
inline unsigned localCameraAxis(unsigned original,unsigned){return original;}
inline bool hudWeight(unsigned,float&,float&){return false;}
#endif
void localPrompt(Cpu &cpu);
void updateQuickEquip(Cpu &cpu);
void interactionTarget(Cpu &cpu);
void interactionPrompt(Cpu &cpu);
bool blockInteraction(Cpu &cpu);
void itemLanded(Cpu &cpu);
void mapLoot(Cpu &cpu);
void embeddedLoot(Cpu &cpu);
bool itemAllocate(Cpu &cpu);
bool itemReplay(Cpu &cpu);
void itemConstruct(Cpu &cpu);
void itemResult(Cpu &cpu);
bool namedDrop(Cpu &cpu);
bool lootRoll(Cpu &cpu);
void pickupGranted(Cpu &cpu);
void trackItem(unsigned object);
bool itemPickup(Cpu &cpu);
void rebornMerchant(Cpu &cpu);
void rebornSets(Cpu &cpu);
void rebornSetTooltip(Cpu &cpu);
void rebornSockets(Cpu &cpu);
void rebornDamageDelta(Cpu &cpu);
void rebornArmorDelta(Cpu &cpu);
void rebornModifierDelta(Cpu &cpu);
void rebornGroundDetails(Cpu &cpu);
bool lootBeams();
void setLootBeams(bool enabled);
unsigned groundItemColor(unsigned obj);
void beamRect(const Cpu &cpu,int x,int y,int w,int h,unsigned color);
bool groundDetails();
void setGroundDetails(bool enabled);
void rebornArmorClasses(Cpu &cpu);
bool rebornSeparateStack(Cpu &cpu);
void startingItem(unsigned variant,unsigned base,unsigned item);
void rebornItemRoll(Cpu &cpu);
void rebornItemName(Cpu &cpu);
void rebornTitleColor(Cpu &cpu);
void rebornTooltipPrice(Cpu &cpu);
void rebornCanBuy(Cpu &cpu);
void rebornCharge(Cpu &cpu);
void rebornSale(Cpu &cpu);
void contentPickup(Cpu &cpu);
bool goldPickup(Cpu &cpu);
bool dispatchHostEvents(Cpu &cpu);
bool nativeCommand(unsigned channel,unsigned address,unsigned length,unsigned caller);
void finishNativeSave();
struct PrivateSave {
    unsigned char command[6]{};
    unsigned owner=4, outcome=0, outcomeToSend=0;
    bool queued=false, sent=false;
    // Both peers resume their own pre-browser machine. Card bytes and room
    // transport are outside machine_state and must never be rolled back.
    enum Stage { idleSave, capture, active, restore, exiting } stage=idleSave;
    std::vector<std::uint8_t> checkpoint;
    bool needsService() const {return stage==capture || stage==restore;}
    enum Step { browse, wait, saved, cancelled };
    void clear(){
        *this={};
        waitingForSave=false;
    }
    Step step(unsigned pad,bool nativeOwner=false){
        // 217678 already excludes remote pads in the original online loop.
        // Its peers keep simulating while the owner uses the card UI.
        if(nativeOwner && stage==idleSave)
            return phase()==playing && pad==saveAccess.local && pad<saveAccess.players ? browse : cancelled;
        if(owner==4 && pad<saveAccess.players && pad<4){
            owner=pad;
            stage=capture;
            saveAccess.resetBrowser();
        }
        if(owner>=4 || pad!=owner || phase()!=playing)return cancelled;
        if(stage==exiting)return outcome==1 ? saved : cancelled;
        waitingForSave=owner!=saveAccess.local;
        return stage!=active || waitingForSave || queued ? wait : browse;
    }
    bool defer(unsigned result){
        // The online disc browser completes locally, without a mirrored
        // command. Only its successful exit may publish staged card pages.
        const bool localExit=stage==idleSave || (stage==exiting && outcome==1 && owner==saveAccess.local);
        if(localExit && phase()==playing && saveAccess.network && !saveAccess.watching()){
            const auto readOnly=std::getenv("RTA_READONLY");
            if(readOnly && !std::strcmp(readOnly,"1"))
                roomNotice.store("Temporary session - progress was not saved");
            else if(saveAccess.interrupted || saveAccess.temporary() || (nativeEvents.load()&512u))
                roomNotice.store("Checkpoint interrupted - try again");
            else {
                const bool staged=saveAccess.stagedSave();
                const bool ok=result==1 && (!staged || (saveAccess.commitNative && saveAccess.commitNative()))
                              && ps2::commit_active_world();
                roomNotice.store(ok?"Checkpoint saved":"Checkpoint save failed - try again");
            }
        }
        if(stage!=active || owner>=4 || outcome || phase()!=playing || owner!=saveAccess.local)return false;
        queued=true;
        outcomeToSend=result;
        return true;
    }
    void send(unsigned char* sample,unsigned local){
        if(!queued || sent || local!=owner)return;
        std::memcpy(sample,"RTASAV",6);
        sample[6]=owner;
        sample[7]=outcomeToSend;
        sent=true;
    }
    void receive(unsigned char* sample,unsigned sender){
        if(std::memcmp(sample,"RTASAV",6))return;
        if(stage==active && owner<4 && sender==owner && sample[6]==owner && !outcome &&
           (sender!=saveAccess.local || (sent && outcomeToSend==sample[7])) &&
           (sample[7]==1 || sample[7]==2)){
            outcome=sample[7];
            stage=restore;
        }
        const unsigned char neutral[]={0,0,128,128,128,128,255,255};
        std::memcpy(sample,neutral,8);
    }
};
inline PrivateSave privateSave;
// Card scheduling only. Never accelerate a spectator, a pending handoff,
// or a transaction that has lost permission to publish its staged image.
inline bool fastCheckpoint(Phase current,unsigned mode,unsigned pad){
    if(mode!=3)return false;
    if(current==idle)return !saveAccess.network;
    if(current!=playing || !saveAccess.stagedSave() || saveAccess.temporary() ||
       saveAccess.watching() || pad!=saveAccess.local || waitingForSave ||
       (nativeEvents.load()&512u))return false;
    // discBrowserActive brackets a single call. Card work also runs between
    // calls, while the local browser remains open and bound to this owner.
    if(privateSave.stage==PrivateSave::idleSave)return saveAccess.browser!=0;
    return !saveAccess.nativeOwner && privateSave.stage==PrivateSave::active &&
           privateSave.owner==pad && !privateSave.queued && !privateSave.outcome;
}
// Mark the exact synchronized input at which all peers leave the private
// browser. The selected character travels separately over the encrypted pipe.
struct ImportSignal {
    unsigned owner=4, pending=0, result=0;
    void send(unsigned char* sample,unsigned local){
        if(owner>=4 || owner!=local || !pending)return;
        std::memcpy(sample,"RTAIMP",6);
        sample[6]=owner;
        sample[7]=pending;
        pending=0;
    }
    void receive(unsigned char* sample,unsigned sender){
        if(std::memcmp(sample,"RTAIMP",6))return;
        if(sender==owner && owner<4 && sample[6]==owner && !result &&
           (sample[7]==1 || sample[7]==2))result=sample[7];
        const unsigned char neutral[]={0,0,128,128,128,128,255,255};
        std::memcpy(sample,neutral,8);
    }
};
inline ImportSignal importSignal;
inline unsigned nextName(unsigned player,unsigned long long frame){
    if(player>=4)return 0;
    if(naming!=int(player)){
        nameKeys.clear();syncedNames.clear();naming=int(player);
    }
    lastNameFrame=frame;
    if(phase()!=playing)return nameKeys.take();
    if(syncedNames.empty())return 0;
    unsigned c=syncedNames.front();syncedNames.pop_front();return c;
}
unsigned code();
void host();
void join(const std::string &ip);
void poll();
void align(unsigned long long frame);
inline unsigned destinationAddress=0;
inline bool editionMismatch=false, gameplayMismatch=false;
// The runtime is shared. The verified game profile selects addresses locally,
// including the instruction fingerprints. A peer never selects a layout.
inline unsigned regional(unsigned us, unsigned eu){
    return destinationAddress==0x41cfd0 ? eu : us;
}
bool needsCheckpoint();
void checkpoint();
bool exchangeCharacter(unsigned owner, std::string& record);
void beginArea();
void finishArea();
void acceptGuest();
void close();
bool sync(unsigned char (&pads)[4][8]);
} // namespace room
} // namespace ps2
