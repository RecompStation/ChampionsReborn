#pragma once
#include <algorithm>
#include <array>
#include <mutex>
#include <map>
#include <memory>
#include <set>
#include <string_view>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <string>
#include <vector>

namespace ps2::campaign {
// The fixed-size room packet has four scrubbed hero records. Borrow only
// their zero prefixes in transit, preserving positions and equipment sentinels.
// Remove the envelope before native validation or character installation.
inline bool transferDefeats(std::string& world,std::string& history,bool pack){
    constexpr unsigned first=0x320+14,stride=0x4c3e,capacity=0x43f0;
    if(world.size()!=0x4bc78)return false;
    auto header=world.data()+first;
    std::uint32_t length{};
    if(pack){
        if(history.empty())return true;
        if(history.size()>4*capacity-8)return false;
        length=unsigned(history.size());
        std::memcpy(header,"DFT1",4);
        std::memcpy(header+4,&length,4);
    }else{
        history.clear();
        if(std::memcmp(header,"DFT1",4))return true;
        std::memcpy(&length,header+4,4);
        if(length>4*capacity-8)return false;
        history.resize(length);
        std::memset(header,0,8);
    }
    for(unsigned at=0;at<length;){
        auto offset=(at+8)%capacity;
        auto ptr=header+(at+8)/capacity*stride+offset;
        auto n=std::min<unsigned>(length-at,capacity-offset);
        if(pack)std::memcpy(ptr,history.data()+at,n);
        else{
            std::memcpy(history.data()+at,ptr,n);
            std::memset(ptr,0,n);
        }
        at+=n;
    }
    return true;
}
// The emulation thread selects the campaign in the normal local menu.
// The disc reader and renderer only consume immutable, preflighted data.
struct CaveFloor {
    std::string slot;
    unsigned size, worldOffset, worldSize;
    std::string terrain;
    std::uint64_t offset{}, key{};
    std::vector<std::uint8_t> archive;
    std::string location;
    std::vector<std::string> pages;
    std::vector<std::uint8_t> onlineArchive;
};
struct Trip {
    std::string name;
    std::vector<std::string> pages;
    std::vector<std::uint8_t> archive;
};
struct Entry {
    // Immutable after startup. Latch once per visit so a key press cannot
    // change the geometry underneath an outstanding disc read.
    std::vector<Trip> trips;
    std::atomic<unsigned> choice{0};
    std::atomic<int> visiting{-1};
    const Trip* destination()const{
        int i=visiting.load();
        return i<0?nullptr:&trips[i];
    }
    CaveFloor caves[3]={{"inmine1",1618868,10624,1591628},
                        {"inmine2",1100852,4864,1082872},
                        {"nitdung2",1058484,4864,1038460}};
    // Each campaign room has a stable host slot. Disc reads never advance
    // a route or decide which exit the player chose.
    std::vector<CaveFloor> rooms;
    std::vector<CaveFloor> links;
    bool chained=false;
    std::atomic<bool> leavingLink{false};
    const CaveFloor* cave(std::uint64_t name)const{
        int index=visiting.load();
        if(index>=0 && !links.empty() && links[index].key==name)return &links[index];
        for(auto& c:rooms)if(c.key==name)return &c;
        for(auto& c:caves)if(c.key==name && !c.archive.empty())return &c;
        return nullptr;
    }
    std::string terrain;
    std::uint64_t offset{};
    std::vector<std::uint8_t> archive;
    std::vector<std::uint8_t> clearedVillage;
    std::atomic<bool> visitedForest{false};
    std::string forestTerrain;
    std::uint64_t forestOffset{};
    std::vector<std::uint8_t> forest;
    std::vector<std::uint8_t> onlineForest;
    // The same template can occur on several floors. Use the level lump's
    // absolute disc offset, never an actor slot, room template or mesh ID.
    using Spawn=std::array<std::uint32_t,3>;
    struct Area {
        std::string slot;
        std::set<Spawn> kills;
        unsigned extent{},objects{};
        bool prepared=false;
        std::vector<std::uint8_t> patch;
    };
    std::mutex defeatLock;
    std::map<std::uint64_t,Area> defeats;
    using DefeatImage=std::shared_ptr<const std::string>;
    DefeatImage cachedDefeats;
    unsigned currentAct=0;
    // Only the active rectangle is populated by the native loader. The rest
    // of the 216-cell stride can still contain another area's exploration.
    struct Fog {
        unsigned width{},height{};
        std::vector<std::uint8_t> seen;
        // Native rooms can reuse a name and dimensions with a new layout.
        // Compare the terrain and orientation, excluding exploration.
        std::vector<std::uint16_t> terrain;
        bool overlayOnly=false;
        void prepare(const std::uint8_t* grid,unsigned w,unsigned h,bool online){
            bool reset=width!=w || height!=h || overlayOnly!=online;
            width=w;
            height=h;
            overlayOnly=online;
            terrain.resize(w*h);
            for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
                auto cell=grid+432*y+2*x;
                auto& tile=terrain[y*w+x];
                unsigned code=cell[0]|((cell[1]&15)<<8);
                if(tile!=code)reset=true;
                tile=code;
            }
            if(reset)seen.assign(w*h,0);
        }
        void merge(std::uint8_t* rows,unsigned first,unsigned end,bool capture){
            for(unsigned y=first;y<std::min(end,height);++y)
                for(unsigned x=0;x<width;++x){
                    auto& cell=rows[432*(y-first)+2*x+1];
                    auto& value=seen[y*width+x];
                    if(capture)value=std::max<unsigned>(value,cell>>4);
                    else if(value>(cell>>4))cell=std::uint8_t((cell&15)|(value<<4));
                }
        }
    };
    std::map<std::string,Fog,std::less<>> maps;
    Fog* activeMap=nullptr; // Stable until forgetMaps, guarded by defeatLock.
    // A portable checkpoint restores the old disc's stair destinations.
    // Keep the departure position for a direct, offline tunnel round trip.
    struct Tunnel {
        float x{},y{};
        std::string slot;
        Area forestCopy;
    } tunnel;
    void forestPosition(float x,float y){
        std::lock_guard guard(defeatLock);
        tunnel.x=x;
        tunnel.y=y;
    }
    void forgetMaps(){activeMap=nullptr;maps.clear();tunnel={};}
    void leaveMap(std::uint8_t* grid){
        std::lock_guard guard(defeatLock);
        if(activeMap)activeMap->merge(grid,0,activeMap->height,true);
        activeMap=nullptr;
    }
    void enterMap(std::uint8_t* grid,std::string_view name,unsigned w,unsigned h,bool online=false){
        if(name.empty() || name.size()>8 || !w || !h || w>216 || h>216)return;
        std::lock_guard guard(defeatLock);
        auto& fog=maps[std::string(name)];
        fog.prepare(grid,w,h,online || onlineSimulation.load());
        if(!fog.overlayOnly)fog.merge(grid,0,h,false);
        activeMap=&fog;
        if(name=="fay1")tunnel={};
    }
    // Online exploration is presentation-only. Never modify lockstep memory.
    void mapOverlay(const std::uint8_t* rows,unsigned top,unsigned bottom,std::vector<std::uint8_t>& copy){
        if(top>=bottom || bottom>216)return;
        std::lock_guard guard(defeatLock);
        if(!activeMap || !activeMap->overlayOnly)return;
        copy.assign(rows,rows+432*(bottom-top));
        activeMap->merge(copy.data(),top,bottom,false);
    }
    // CON US MC_SetActByLevelName (250c10) matches the five save tables
    // at 42e238. MC_SetNewAct normally resets the RAM slot. Ignore
    // unlisted cinematic transitions. These are the corresponding host slots.
    static unsigned conAct(std::string_view slot){
        static constexpr std::string_view groups[]={
            "hub fay1 fay2 fay3 honor honor2 innpit inmine1 inmine2 nitdung2 watbonus stomedal valmedal stobonus innovat1 innovat2 boar1 fire1 fire2",
            "drundar storm1 storm2 wat1 valor swamp1 swamp2 storm3 storm5 dis2",
            "tormentb islgoth islgnome islsm1 islc1 islc2 islsm3a watg2a watg2b watg2c wate2a wate2b wate2c tormedal storm1a torment3 tormenta",
            "strife blood1 nit1 nitdung4 pvptor torbonus drunare storm1b",
            "islsm2a drunarm bossgood storm1c"
        };
        for(unsigned i=0;i<5;i++){
            auto names=groups[i];
            while(!names.empty()){
                auto sep=names.find(' ');
                if(names.substr(0,sep)==slot)return i+1;
                if(sep==names.npos)break;
                names.remove_prefix(sep+1);
            }
        }
        return 0;
    }
    void entered(std::string_view slot){
        auto act=conAct(slot);
        if(!act)return;
        std::lock_guard guard(defeatLock);
        if(currentAct && act!=currentAct){
            defeats.clear();
            forgetMaps();
            cachedDefeats.reset();
        }
        if(slot=="honor" || slot=="honor2" || slot=="innpit"){
            tunnel.slot=slot;
            tunnel.forestCopy={};
        }else if(slot!="fay1")tunnel={};
        currentAct=act;
    }
    void clearDefeats(){
        std::lock_guard guard(defeatLock);
        defeats.clear();
        forgetMaps();
        currentAct=0;
        cachedDefeats.reset();
    }
    void defeat(std::uint64_t level,unsigned extent,Spawn spawn,std::string_view slot){
        if(slot.empty() || slot.size()>8)return;
        std::lock_guard guard(defeatLock);
        auto& area=defeats[level];
        area.slot=slot;
        area.extent=extent;
        if(area.kills.insert(spawn).second){
            cachedDefeats.reset();
            area.prepared=false;
            area.patch.clear();
        }
    }
    // Save portable slot names, never ISO offsets, live pointers or patches.
    // Each group is an eight-byte slot, u32 count and exact XYZ bit patterns.
    DefeatImage snapshotDefeats(){
        std::lock_guard guard(defeatLock);
        if(!cachedDefeats){
            auto bytes=std::make_shared<std::string>();
            for(auto& [level,area]:defeats){
                bytes->append(area.slot);
                bytes->append(8-area.slot.size(),'\0');
                std::uint32_t count=unsigned(area.kills.size());
                bytes->append(reinterpret_cast<const char*>(&count),4);
                for(auto& spawn:area.kills)bytes->append(reinterpret_cast<const char*>(spawn.data()),12);
            }
            cachedDefeats=bytes;
        }
        return cachedDefeats;
    }
    template<class Resolve>
    bool restoreDefeats(std::string_view bytes,Resolve resolve){
        decltype(defeats) restored;
        unsigned act=0;
        if(bytes.size()>262144)return false;
        while(!bytes.empty()){
            if(bytes.size()<12 || restored.size()>=128)return false;
            auto slot=bytes.substr(0,8);
            while(!slot.empty() && !slot.back())slot.remove_suffix(1);
            if(slot.empty() || slot.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789")!=slot.npos)return false;
            auto count=word(reinterpret_cast<const std::uint8_t*>(bytes.data()+8));
            bytes.remove_prefix(12);
            if(!count || count>bytes.size()/12)return false;
            auto [level,extent]=resolve(std::string(slot));
            if(!level || !extent || restored.contains(level))return false;
            auto& area=restored[level];
            area.slot=slot;
            area.extent=extent;
            if(selected.load() && !act)act=conAct(slot);
            for(unsigned i=0;i<count;++i){
                Spawn spawn;
                std::memcpy(spawn.data(),bytes.data(),12);
                bytes.remove_prefix(12);
                if(!area.kills.insert(spawn).second)return false;
            }
        }
        std::lock_guard guard(defeatLock);
        defeats.swap(restored);
        forgetMaps();
        cachedDefeats.reset();
        currentAct=act;
        return true;
    }
    static bool ordinary(std::string_view kind){
        // Positive list of regular combat placements on both discs. Do
        // not remove props, encounter controllers, bosses or friendly NPCs.
        static const std::set<std::string,std::less<>> types={
            "amphian","ant","antblack","antdrone","antdroneblack","anttough","avataragony",
            "badger","bbeetle","blackwidow","bubonian","bubonianarcher","bubonianshaman",
            "buboniantough","clockworkcutter","clockworkhammer","cloudgiant","creep",
            "cyclopsgrey","demon","demonfire","demonwater","drachnid","droid","earthelemental",
            "femaledarkelf","femaledarkelfnecro","femaledarkelfsoldier","fgoblin","fgoblinarcher",
            "fgoblinrecruit","fgoblinshaman","fgoblinsoldier","firebeetle","frog","froglock",
            "ghoul","ghulblue","gladiator","gladiatorbare","gladiatorroman","goblin","goblinarcher",
            "goblinrecruit","goblinshaman","goblinsoldier","gremlin","hag","kobold","koboldshaman",
            "koboldtough","lavamonster","lbeetle","maledarkelf","maledarkelfarcher",
            "maledarkelfassassin","maledarkelfknight","maledarkelfsoldier","maledarkelfspear",
            "maledarkelfstar","minotaur","mosquito","mosquitolarge","mummydesertshaman",
            "mummydesertsoldier","mummydsh","mummyeliteshaman","mummyesh","mummyeso",
            "mummytemplesoldier","mummytsh","mummytso","ogre","orc","orc2archer","orc2soldier",
            "orcarcher","orcrecruit","orcshaman","orcsoldier","samurai","scorpion","seamonster",
            "skeleton","skeletonaxe","skeletonblue","skeletonbow","skeletonred","skeletonspear",
            "skeletonsworddhw","skeletonswordohw","smallspider","snobadge","snowbeast",
            "tormentor","tormentorgreen","tormentororange","ulthork","vampire","warboar",
            "warboarsmall","warwraith","watskel","wraith"
        };
        if(kind.size()>32)return false;
        std::string name(kind);
        for(char& ch:name)if(ch>='A' && ch<='Z')ch+='a'-'A';
        return types.contains(name);
    }
    static unsigned word(const std::uint8_t* p){
        std::uint32_t v;
        std::memcpy(&v,p,4);
        return v;
    }
    // Use the US camera settings in Reborn. The EU fire1 customVars row
    // adds a pitch override, while fire2 changes the second pitch value.
    // Keep the record and string pool sizes intact for sector-split reads.
    static bool fireCamera(unsigned floor,std::vector<std::uint8_t>& objects){
        if(floor==2 && objects.size()==9386 && word(objects.data()+4)==7912 &&
           !std::memcmp(objects.data()+9152,"camPitch2=12000\r",17)){
            objects[9152+11]='1';
            return true;
        }
        if(floor!=1 || objects.size()!=8342 || word(objects.data()+4)!=7416)return false;
        auto row=objects.data()+7348;
        auto pool=objects.data()+7416;
        if(word(row)!=666 || word(row+4)!=68 || word(row+28)!=727 ||
           std::memcmp(pool+666,"customVars",11) || std::memcmp(pool+727,"camPitch2=11750\r",17) ||
           word(row+64)!=0)return false;
        std::memmove(row+28,row+32,36);
        return true;
    }
    static void filterObjects(Area& area,const std::uint8_t* src,unsigned len,const Tunnel* trip=nullptr){
        unsigned matching=0,nearby=0;
        unsigned count=word(src),pool=word(src+4),at=8,kept=0;
        if(pool<8 || pool>=len)return;
        std::vector<std::uint8_t> out(8);
        for(unsigned j=0;j<count;j++){
            if(pool-at<24)return;
            auto row=src+at;
            unsigned key=word(row),bytes=word(row+4)&65535;
            if(bytes<24 || bytes%4 || bytes>pool-at || key>=len-pool)return;
            at+=bytes;
            Spawn spawn;
            std::memcpy(spawn.data(),row+8,12);
            if(area.kills.contains(spawn)){
                std::string_view kind(reinterpret_cast<const char*>(src+pool+key),len-pool-key);
                auto end=kind.find('\0');
                bool remove=end!=kind.npos && ordinary(kind.substr(0,end));
                // Keep named/scripted groups, waits, rewards and unknown fields.
                for(unsigned pos=20;remove && pos<bytes;pos+=4){
                    auto field=word(row+pos);
                    if(!field)break;
                    if(field>=len-pool)return;
                    std::string_view value(reinterpret_cast<const char*>(src+pool+field),len-pool-field);
                    remove=value.starts_with("radius=") || value.starts_with("visualarc=") ||
                           value.starts_with("visualrange=") || value.starts_with("weather=") ||
                           value.starts_with("water=");
                }
                if(remove)continue;
            }
            // Swap only the two from= references in the transient object
            // list. Keep the disc's safe landings, heights and facing angles.
            if(trip && bytes==28 && key+8<=len-pool && !std::memcmp(src+pool+key,"Player1",8)){
                unsigned field=word(row+20);
                if(field<len-pool){
                    std::string_view prop(reinterpret_cast<const char*>(src+pool+field),len-pool-field);
                    prop=prop.substr(0,prop.find('\0'));
                    if(prop=="from=honor" || prop=="from=honor2" || prop=="from=innpit"){
                        unsigned ref=unsigned(out.size())+20;
                        if(prop.substr(5)==trip->slot)matching=ref;
                        float xy[2];
                        std::memcpy(xy,row+8,sizeof xy);
                        float dx=xy[0]-trip->x,dy=xy[1]-trip->y;
                        if(dx*dx+dy*dy<300*300)nearby=ref;
                    }
                }
            }
            out.insert(out.end(),row,row+bytes);
            ++kept;
        }
        if(at!=pool)return;
        if(matching && nearby && matching!=nearby)
            std::swap_ranges(out.begin()+matching,out.begin()+matching+4,out.begin()+nearby);
        else if(kept==count)return;
        unsigned strings=unsigned(out.size());
        std::memcpy(out.data(),&kept,4);
        std::memcpy(out.data()+4,&strings,4);
        out.insert(out.end(),src+pool,src+len);
        out.resize(len);
        area.patch=std::move(out);
    }
    // Read only the directory and objects member, once per changed area.
    // Keep the original member extent so sector-split reads agree.
    template<class Read>
    static void prepareObjects(Area& area,Read read,const Tunnel* trip=nullptr){
        std::array<std::uint8_t,2048> header;
        if(area.extent<header.size() || !read(0,header.data(),header.size()))return;
        unsigned entries=word(header.data());
        if(entries>(header.size()-4)/12)return;
        for(unsigned i=0;i<entries;i++){
            auto entry=header.data()+4+12*i;
            unsigned name=word(entry),off=word(entry+4),len=word(entry+8);
            if(name>header.size()-11 || std::memcmp(header.data()+name,"objects.ob",11))continue;
            if(len<8 || len>1024*1024 || off>area.extent || len>area.extent-off)return;
            std::vector<std::uint8_t> bytes(len);
            if(!read(off,bytes.data(),len))return;
            area.objects=off;
            filterObjects(area,bytes.data(),len,trip);
            area.prepared=true;
            return;
        }
    }
    template<class Read>
    void nativeObjects(std::uint64_t start,void* data,std::size_t size,const Read& read){
        if(selected.load() || !size)return;
        std::lock_guard guard(defeatLock);
        auto it=defeats.upper_bound(start);
        if(it!=defeats.begin())--it;
        for(;it!=defeats.end() && it->first<start+size;++it){
            auto& [level,area]=*it;
            if(start>=level+area.extent)continue;
            if(!area.prepared)prepareObjects(area,[&](unsigned off,void* dst,std::size_t n){
                return read(level+off,dst,n)==n;
            });
            copyRange(start,data,size,level+area.objects,area.patch);
        }
    }
    void campaignLevel(std::uint64_t start,void* data,std::size_t size,std::uint64_t level,
                       const std::vector<std::uint8_t>& lump,std::string_view slot){
        if(start>=level+lump.size() || start+size<=level)return;
        if(start<=level && size)entered(slot);
        copyRange(start,data,size,level,lump);
        std::lock_guard guard(defeatLock);
        auto it=defeats.find(level);
        bool returning=slot=="fay1" && !onlineSimulation.load() && !tunnel.slot.empty();
        if(!returning && it==defeats.end())return;
        auto& area=returning?tunnel.forestCopy:it->second;
        if(returning && !area.prepared){
            area.extent=unsigned(lump.size());
            if(it!=defeats.end())area.kills=it->second.kills;
        }
        if(!area.prepared)prepareObjects(area,[&](unsigned off,void* dst,std::size_t n){
            if(off>lump.size() || n>lump.size()-off)return false;
            std::memcpy(dst,lump.data()+off,n);
            return true;
        },returning?&tunnel:nullptr);
        copyRange(start,data,size,level+area.objects,area.patch);
    }
    std::atomic<bool> onlineSimulation{false};
    std::uint64_t textOffset{};
    std::vector<std::uint8_t> text;
    std::uint64_t wizardOffset{};
    std::vector<std::uint8_t> wizard;
    // The host's bust archive is smaller than CON's full portrait set.
    // Select the script-specific bank when the corresponding level loads.
    struct CounterBank {
        std::uint64_t level;
        std::vector<std::uint8_t> bytes;
    };
    std::uint64_t counterOffset{};
    std::vector<CounterBank> counters;
    std::atomic<int> activeCounter{-1};
    std::atomic<bool> selected{false};
    bool checkpoints=false;
    bool permanent=false;
    const char* checkpointLabel() const {
        return permanent?"Champions of Norrath":checkpoints?"Champions of Norrath (Test)":"Champions of Norrath (No Saves)";
    }
    unsigned revision=0; // emulation thread, including card I/O
    void select(bool active){
        if(selected.load()==active)return;
        visiting=-1;
        leavingLink=false;
        visitedForest=false;
        clearDefeats();
        selected=active;
        ++revision;
    }
    bool ready()const{return !archive.empty();}
    // A restored title state can predate the campaign overlay. Leave
    // successful localized lookups alone and recover only the disc's
    // own 16 rotating NF: buffers immediately after its lookup.
    unsigned missingLabel(std::uint8_t* ram,unsigned size,unsigned world,unsigned key,
                          unsigned slot,bool pal)const{
        constexpr unsigned slots=16,stride=40,entries=8192;
        const unsigned ring=pal?0x7cd8a0:0x7caea0;
        if(size<ring+slots*stride || slot<ring || slot>=ring+slots*stride ||
           (slot-ring)%stride || std::memcmp(ram+slot,"N\0F\0:\0",6) || !key || key>=size)return 0;
        const auto end=static_cast<const std::uint8_t*>(std::memchr(ram+key,0,std::min(128u,size-key)));
        if(!end || end==ram+key)return 0;
        const unsigned len=unsigned(end-(ram+key));
        auto equal=[&](const std::uint8_t* p){
            auto fold=[](unsigned c){return c>='A' && c<='Z'?c+32:c;};
            for(unsigned j=0;j<len;++j)if(fold(p[j])!=fold(ram[key+j]))return false;
            return !p[len];
        };
        // A translated row with different capitalization may have been
        // indexed under another hash. Prefer the currently loaded language.
        for(unsigned i=0;i<entries;++i){
            unsigned row;
            std::memcpy(&row,ram+ring-4*entries+i*4,4);
            if(row<0x100000 || row>=size-len || !equal(ram+row))continue;
            const unsigned value=(row+len+2)&~1u;
            for(unsigned at=value;at+1<size && at-value<4096;at+=2)
                if(!ram[at] && !ram[at+1])return value;
        }
        if(!selected.load())return 0;
        if(auto local=caption(ram,size,world,key))return local;
        // Only the mounted CON vocabulary is available outside guest RAM.
        // Copy a complete short label into the same native slot. Longer
        // captions must remain in their owning WORLD, never spill into
        // the next slot or overwrite a translated message.
        if(text.size()<16)return 0;
        unsigned start,bytes;
        std::memcpy(&start,text.data()+8,4);
        std::memcpy(&bytes,text.data()+12,4);
        if(start>text.size() || bytes>text.size()-start || (start&1))return 0;
        const auto bank=text.data()+start;
        for(unsigned at=0;at<bytes && bank[at];){
            const unsigned row=at;
            while(at<bytes && bank[at])++at;
            if(at==bytes)return 0;
            const bool match=at-row==len && equal(bank+row);
            const unsigned value=(at+2)&~1u;
            at=value;
            while(at+1<bytes && (bank[at] || bank[at+1]))at+=2;
            if(at+1>=bytes)return 0;
            at+=2;
            if(match){
                if(at-value>stride || at-value==2)return 0;
                std::memcpy(ram+slot,bank+value,at-value);
                return slot;
            }
        }
        return 0;
    }
    // Captions live in retired geometry space in the current WORLD. Return
    // only a validated guest string, never a pointer into the host archive.
    unsigned caption(const std::uint8_t* ram,unsigned size,unsigned world,unsigned key)const{
        if(!world || world>=size || key>=size || !selected.load())return 0;
        auto end=static_cast<const std::uint8_t*>(std::memchr(ram+key,0,std::min(128u,size-key)));
        if(!end || end==ram+key)return 0;
        unsigned len=unsigned(end-(ram+key));
        for(auto& room:rooms){
            auto& b=onlineSimulation.load() && !room.onlineArchive.empty()?room.onlineArchive:room.archive;
            auto word=[&](unsigned at){unsigned v;std::memcpy(&v,b.data()+at,4);return v;};
            if(b.size()<16 || word(0)>(b.size()-4)/12)continue;
            for(unsigned i=0;i<word(0);++i){
                unsigned pos=4+i*12,name=word(pos);
                if(name>b.size()-9 || std::memcmp(b.data()+name,"zone.uni",9))continue;
                unsigned off=word(pos+4),n=word(pos+8);
                if(off<room.worldOffset || off>b.size() || n>b.size()-off)break;
                unsigned delta=off-room.worldOffset;
                if(delta>size-world || n>size-world-delta ||
                   std::memcmp(ram+world+delta,b.data()+off,n))break;
                for(unsigned at=0;at<n;){
                    unsigned start=at;
                    while(at<n && b[off+at])++at;
                    if(at==start || at==n)break;
                    bool match=at-start==len;
                    for(unsigned j=0;match && j<len;++j){
                        auto fold=[](unsigned ch){return ch>='A' && ch<='Z'?ch+32:ch;};
                        match=fold(b[off+start+j])==fold(ram[key+j]);
                    }
                    unsigned text=(at+2)&~1u;
                    at=text;
                    while(at+1<n && (b[off+at] || b[off+at+1]))at+=2;
                    if(at+1>=n)break;
                    if(match)return world+delta+text;
                    at+=2;
                }
                break;
            }
        }
        return 0;
    }
    void overlay(std::uint64_t start,void* data,std::size_t size){
        // The title loads the shared vocabulary before campaign selection.
        if(!text.empty())copyRange(start,data,size,textOffset,text);
        if(selected.load()){
            for(unsigned i=0;i<counters.size();++i)
                if(start<=counters[i].level && start+size>counters[i].level)activeCounter=int(i);
            if(int i=activeCounter.load();i>=0)
                copyRange(start,data,size,counterOffset,counters[i].bytes);
            if(!wizard.empty())copyRange(start,data,size,wizardOffset,wizard);
            campaignLevel(start,data,size,offset,archive,"hub");
            if(start<=offset && start+size>offset)
                std::fprintf(stderr,"[campaign] village read cleared=%d\n",int(visitedForest.load()));
            if(visitedForest.load())copyRange(start,data,size,offset,clearedVillage);
            if(!trips.empty()){
                if(start<=offset && start+size>offset){
                    leavingLink=false;
                    int old=visiting.exchange(-1);
                    if(old>=0)choice=(old+1)%trips.size();
                }
                if(start<forestOffset+forest.size() && start+size>forestOffset){
                    // Advance once per link -> forest handoff, even if
                    // either LMP is delivered in several reads.
                    if(chained && leavingLink.exchange(false)){
                        int next=visiting.load()+1;
                        if(next>0 && next<int(trips.size()))visiting=next;
                    }
                    int empty=-1;
                    visiting.compare_exchange_strong(empty,int(choice.load()));
                }
            }
            auto trip=destination();
            const bool online=onlineSimulation.load();
            const auto& level=trip?trip->archive:online && !onlineForest.empty()?onlineForest:forest;
            if(trip)copyRange(start,data,size,forestOffset,level);
            else campaignLevel(start,data,size,forestOffset,level,"fay1");
            if(trip && !links.empty()){
                auto& link=links[trip-trips.data()];
                if(chained && start<link.offset+link.archive.size() && start+size>link.offset)
                    leavingLink=true;
                copyRange(start,data,size,link.offset,link.archive);
            }
            for(auto& c:rooms)campaignLevel(start,data,size,c.offset,
                online && !c.onlineArchive.empty()?c.onlineArchive:c.archive,c.slot);
            for(auto& c:caves)if(!c.archive.empty())campaignLevel(start,data,size,c.offset,c.archive,c.slot);
        }
    }
    static void copyRange(std::uint64_t start,void* data,std::size_t size,
                          std::uint64_t offset,const std::vector<std::uint8_t>& archive){
        if(start>=offset+archive.size() || start+size<=offset)return;
        auto first=std::max(start,offset);
        auto last=std::min<std::uint64_t>(start+size,offset+archive.size());
        std::memcpy(static_cast<std::uint8_t*>(data)+(first-start),archive.data()+(first-offset),last-first);
    }
};
inline Entry kelethin;

// Guest-only extension below the first ELF segment. The image is built
// from the selected CON disc and installed once before its first spawn.
inline constexpr unsigned orcBase=0xe0000, orcSize=0x4000;
inline std::vector<std::uint8_t> orcImage;
inline constexpr unsigned orcResources=orcBase+0x3000, orcVtable=orcBase+0x3400;
inline std::atomic<bool> orcInstalled{false};
inline constexpr unsigned cthuluBase=orcBase+orcSize,cthuluResources=cthuluBase+0x3000;
// One stable UTF-16 buffer per area in the extension after both actor images.
// A new lookup must not overwrite a caption that is still fading out.
struct AreaName { const char* slot; char16_t title[32]; };
template<std::size_t N>
unsigned areaName(std::uint8_t* ram,unsigned size,unsigned key,const AreaName (&names)[N]){
    constexpr unsigned base=cthuluBase+orcSize;
    static_assert(base+64*N<=0x100000);
    if(!key || key>=size || size<base+64*N)return 0;
    for(unsigned i=0;i<N;++i){
        const char* slot=names[i].slot;
        unsigned j=0;
        while(j<size-key && slot[j] && ram[key+j]==slot[j])++j;
        if(j==size-key || slot[j] || ram[key+j])continue;
        unsigned addr=base+64*i;
        std::memcpy(ram+addr,names[i].title,sizeof(names[i].title));
        return addr;
    }
    return 0;
}
inline std::vector<std::uint8_t> cthuluImage;
inline std::atomic<bool> cthuluInstalled{false};
inline bool isCthulu(const std::uint8_t* ram,unsigned size,unsigned key){
    return kelethin.selected.load() && size>=cthuluBase+orcSize && key && key<=size-7 &&
           !std::memcmp(ram+key,"cthulu",7) && cthuluImage.size()==orcSize;
}
inline void installCthulu(std::uint8_t* ram){
    if(cthuluInstalled && !std::memcmp(ram+cthuluBase,cthuluImage.data(),16))return;
    std::memcpy(ram+cthuluBase,cthuluImage.data(),orcSize);
    cthuluInstalled=true;
    std::fprintf(stderr,"[campaign] Cthulu module installed\n");
}
inline bool validCthuluImage(bool pal){
    if(cthuluImage.size()!=orcSize)return false;
    std::uint64_t hash=0xcbf29ce484222325ull;
    for(auto byte:cthuluImage)hash=(hash^byte)*0x100000001b3ull;
    return pal ? (hash==0xe61c483a863a05d3ull || hash==0x2455e669adcdeb8cull)
               : (hash==0x40bb90d805f71502ull || hash==0xb8355631dc3c0ab9ull);
}
// Reject stale staging files and images built for another host ABI.
inline bool validOrcImage(bool pal){
    if(orcImage.size()!=orcSize)return false;
    std::uint64_t hash=0xcbf29ce484222325ull;
    for(auto byte:orcImage)hash=(hash^byte)*0x100000001b3ull;
    return pal ? (hash==0x457dbaf9925b7efdull || hash==0xbffd73910fe79efdull)
               : (hash==0x50d9a782c4af0008ull || hash==0x61996290e5eae680ull);
}
inline bool isSuperOrc(const std::uint8_t* ram,unsigned size,unsigned key){
    return kelethin.selected.load() && size>=orcBase+orcSize && key && key<=size-9 &&
           !std::memcmp(ram+key,"SuperOrc",9) && orcImage.size()==orcSize;
}
inline void installOrc(std::uint8_t* ram){
    if(orcInstalled && !std::memcmp(ram+orcBase,orcImage.data(),16))return;
    std::memcpy(ram+orcBase,orcImage.data(),orcSize);
    orcInstalled=true;
    std::fprintf(stderr,"[campaign] SuperOrc module installed\n");
}
}
