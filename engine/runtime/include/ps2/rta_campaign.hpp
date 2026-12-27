#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <string>
#include <vector>

namespace ps2::campaign {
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
    const char* joinLabel() const {
        return permanent?"Join CON":checkpoints?"Join CON (Test)":"Join CON (No Saves)";
    }
    unsigned revision=0; // emulation thread, including card I/O
    void select(bool active){
        if(selected.load()==active)return;
        visiting=-1;
        leavingLink=false;
        visitedForest=false;
        selected=active;
        ++revision;
    }
    bool ready()const{return !archive.empty();}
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
            copyRange(start,data,size,offset,archive);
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
            copyRange(start,data,size,forestOffset,trip?trip->archive:
                      online && !onlineForest.empty()?onlineForest:forest);
            if(trip && !links.empty()){
                auto& link=links[trip-trips.data()];
                if(chained && start<link.offset+link.archive.size() && start+size>link.offset)
                    leavingLink=true;
                copyRange(start,data,size,link.offset,link.archive);
            }
            for(auto& c:rooms)copyRange(start,data,size,c.offset,
                online && !c.onlineArchive.empty()?c.onlineArchive:c.archive);
            for(auto& c:caves)if(!c.archive.empty())copyRange(start,data,size,c.offset,c.archive);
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
