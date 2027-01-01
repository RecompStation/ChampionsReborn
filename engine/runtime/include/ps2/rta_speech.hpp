#pragma once
#include "champions/platform.hpp"
#include "ps2/rta_comfort.hpp"
#include "champions/animation.hpp"
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <vector>

namespace ps2::campaign {
struct Speech {
    struct Talk {
        char name[32], archive[32], subtitle[16], key[16];
        champions::animation::Rig rig;
    };
    std::vector<Talk> talks;
    const Talk* speaker{};
    unsigned ticks{}, duration{};
    bool loadTalk(std::ifstream in){
        while(in.peek()!=EOF){
            Talk t{};
            unsigned size{};
            if(talks.size()>=4096 || !in.read(t.name,32) || !in.read(t.archive,32) ||
               !in.read(t.subtitle,16) || !in.read(t.key,16) ||
               !in.read(reinterpret_cast<char*>(&size),4) || size>16777216)return false;
            std::vector<std::uint8_t> bytes(size);
            if(!in.read(reinterpret_cast<char*>(bytes.data()),size))return false;
            if(t.rig.load(bytes) && t.rig.frames)talks.push_back(std::move(t));
        }
        return true;
    }
    struct Clip {
        char subtitle[16], key[16];
        std::uint32_t rate{}, samples{}, events{}, end{};
        std::streamoff offset{};
    };
    struct Audio {
        unsigned rate{};
        std::vector<std::int16_t> pcm,right;
    };
    std::ifstream bankFile;
    std::vector<Clip> clips;
    std::shared_ptr<Audio> pending,current;
    unsigned narrations{};
    static constexpr std::uint32_t narrationRow=0xffffffffu;
    std::uint32_t rowSlot{}, cutSlot{}, previous{};
    // Low 16 bits are a one-based clip index. A new generation also
    // restarts the same line if a conversation reopens between batches.
    std::atomic<unsigned> command{0};
    unsigned playing{};
    std::uint64_t phase{};

    bool load(std::ifstream in, bool eu) {
        in.seekg(0,std::ios::end);
        const std::streamoff length=in.tellg();
        if(length<8 || length>1024*1024*1024)return false;
        in.seekg(0);
        char magic[4];
        std::uint32_t count{}, tracks{};
        auto read=[&](std::uint32_t& n){return bool(in.read(reinterpret_cast<char*>(&n),4));};
        if(!in.read(magic,4) || !read(count) || count>4096)return false;
        // CSP4 puts the CUT signature before each stereo clip. CSP2/3
        // retain the single trailing signature used by isolated replays.
        const bool indexed=!std::memcmp(magic,"CSP4",4);
        if(indexed){
            if(!read(tracks) || !tracks || tracks>32 || tracks>count)return false;
        }else if(!std::memcmp(magic,"CSP2",4) || !std::memcmp(magic,"CSP3",4)){
            if(!count || (magic[3]=='2' && count!=1))return false;
            tracks=1;
        }else if(std::memcmp(magic,"CSP1",4))return false;
        std::vector<Clip> bank(count);
        for(unsigned i=0;i<count;++i){
            auto& c=bank[i];
            if(indexed && i<tracks && (!read(c.events) || !read(c.end)))return false;
            if(!in.read(c.subtitle,16) || !in.read(c.key,16) ||
               !read(c.rate) || !read(c.samples) || !c.subtitle[0] || !c.key[0] ||
               c.rate<8000 || c.rate>48000 || (i<tracks && c.rate!=48000) ||
               !c.samples || c.samples>16*1024*1024)return false;
            c.offset=in.tellg();
            auto next=c.offset+c.samples*(i<tracks ? 4 : 2);
            if(next>length || !in.seekg(next))return false;
        }
        if(!indexed && tracks && (!read(bank[0].events) || !read(bank[0].end)))return false;
        for(unsigned i=0;i<tracks;++i){
            if(!bank[i].events || !bank[i].end)return false;
            for(unsigned j=0;j<i;++j)
                if(bank[i].events==bank[j].events && bank[i].end==bank[j].end)return false;
        }
        if(in.tellg()!=length)return false;
        bankFile=std::move(in);
        narrations=tracks;
        clips.swap(bank);
        // Active DBIN row in the two supported RTA boot executables.
        cutSlot=eu ? 0x4515e0 : 0x44fce0;
        rowSlot=eu ? 0x8e5760 : 0x8e2d60;
        return true;
    }

    // Cinematics consume CUT events independently of the interactive
    // dialogue window. Use the guest cursor so pause and skip cannot
    // schedule future lines, even when captions are disabled.
    std::uint32_t lastCut{}, lastTick{};
    bool skipping{};
    std::uint32_t cinematic(const std::uint8_t* ram, std::size_t size) {
        auto word=[&](std::size_t pos){
            std::uint32_t value{};
            std::memcpy(&value,ram+pos,4);
            return value;
        };
        if(cutSlot+0x44>size) return 0;
        const std::size_t cut=word(cutSlot+4), table=word(cutSlot+0x3c);
        const auto tick=word(cutSlot);
        // Start advances the scene clock by a second per frame while
        // draining events. Silence the whole fast-forward, including gaps.
        const bool started=cut!=lastCut || tick<lastTick;
        if(started) skipping=false;
        else if(tick-lastTick>1) skipping=true;
        lastCut=std::uint32_t(cut);
        lastTick=tick;
        if(skipping) return 0;
        const auto cursor=word(cutSlot+0x1c), rows=word(cutSlot+0x40);
        if(!cut || cut+16>size) return 0;
        const auto count=word(cut+8);
        const auto events=cut+word(cut+4);
        if(!count || cursor>=count || count>65536 || events<cut+16 ||
           events+20*count>size) return 0;
        if(started)
            std::fprintf(stderr,"[campaign] timeline cues=%u end=%08x\n",count,word(events+20*(count-1)));
        if(!cursor) return 0;
        unsigned line=0;
        bool active=false;
        for(unsigned i=0;i<cursor;++i){
            auto cue=word(events+20*i+4);
            if(cue==0xff9d){ ++line; active=true; } // actor -99, dialogue start
            if(cue==0x1ff9d) active=false;          // dialogue end
        }
        // Standalone narration has a CUT cursor but no interactive DBIN
        // pointer. Match its exact event count and final cue timestamp.
        if(active && line==1)
            for(unsigned i=0;i<narrations;++i)
                if(count==clips[i].events && word(events+20*(count-1))==clips[i].end)
                    return narrationRow-i;
        if(!table || !rows || rows>255 || table+1096*rows>size || ram[table]!=rows) return 0;
        return active && line<=rows ? std::uint32_t(table+1096*(line-1)) : 0;
    }

    void update(const std::uint8_t* ram, std::size_t size, bool selected) {
        if(!rowSlot) return;
        std::uint32_t row{};
        if(selected && rowSlot+4<=size) std::memcpy(&row,ram+rowSlot,4);
        // DBIN is selected before the camera swoop. The dialogue menu's
        // active word becomes nonzero when its first page is revealed.
        if(selected && !row) row=cinematic(ram,size);
        else {
            lastCut=0;
            if(row && !ram[rowSlot-184])row=0;
        }
        if(row==previous){
            if(speaker && ++ticks>=duration)speaker=nullptr;
            return;
        }
        ticks=0;
        speaker=nullptr;
        previous=row;
        unsigned index=0;
        if(narrationRow-row<narrations){
            index=narrationRow-row+1;
        }else if(row && row+std::size_t(1096)<=size){
            for(unsigned i=narrations;i<clips.size();++i){
                const auto& c=clips[i];
                if(!std::strncmp(c.subtitle,reinterpret_cast<const char*>(ram+row+33),16) &&
                   !std::strncmp(c.key,reinterpret_cast<const char*>(ram+row+49),16)){
                    index=i+1;
                    break;
                }
            }
        }
        // Only the simulation thread touches the bank. Publish a complete
        // clip before notifying the mixer, including both narration channels.
        std::shared_ptr<Audio> data;
        if(index){
            const auto& c=clips[index-1];
            if(selected && !std::strncmp(c.key,"goodend",16)){
                unsigned difficulty=0;
                const unsigned address=rowSlot==0x8e5760?0x4f8a9cu:0x4f719cu;
                if(address+4<=size)std::memcpy(&difficulty,ram+address,4);
                comfort::playClock.completed=difficulty>=1 && difficulty<=3?difficulty:1;
            }
            data=std::make_shared<Audio>();
            data->rate=c.rate;
            data->pcm.resize(c.samples);
            if(index<=narrations)data->right.resize(c.samples);
            bankFile.clear();
            if(!bankFile.seekg(c.offset) ||
               !bankFile.read(reinterpret_cast<char*>(data->pcm.data()),c.samples*2) ||
               (!data->right.empty() && !bankFile.read(reinterpret_cast<char*>(data->right.data()),c.samples*2))){
                std::fprintf(stderr,"[campaign] Failed reading %.16s\n",c.key);
                data.reset();
                index=0;
            }else{
                std::fprintf(stderr,"[campaign] speech %.16s\n",c.key);
                for(const auto& t:talks)
                    if(!std::strncmp(t.subtitle,c.subtitle,16) && !std::strncmp(t.key,c.key,16)){
                        speaker=&t;
                        duration=unsigned(std::uint64_t(c.samples)*(rowSlot==0x8e5760?50:60)/c.rate);
                        break;
                    }
            }
        }
        std::atomic_store(&pending,std::move(data));
        command.store(((command.load()+65536u)&0xffff0000u)|index);
    }

    void audio(champions::platform::StereoMix& mix) {
        const unsigned next=command.load();
        if(next!=playing){
            current=std::atomic_load(&pending);
            playing=next;
            phase=0;
        }
        unsigned id=playing&65535;
        if(!id || !current) return;
        const auto& c=*current;
        auto i=std::size_t(phase/48000);
        if(i>=c.pcm.size()) return;
        int a=c.pcm[i], b=c.pcm[std::min(i+1,c.pcm.size()-1)];
        int sample=a+int(std::int64_t(b-a)*int(phase%48000)/48000);
        mix.add(sample,c.right.empty()?sample:c.right[i]);
        phase+=c.rate;
    }
};
inline Speech speech;
}
