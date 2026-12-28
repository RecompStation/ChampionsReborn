#pragma once
#include "champions/platform.hpp"
#include <atomic>
#include <cstdio>
#include <fstream>
#include <memory>
#include <vector>

namespace ps2::campaign {
// Terrain loads at most two compressed cues. The mixer owns the playback
// cursor and never opens the ISO, seeks a file or scans for end markers.
class LevelMusic {
    struct Row { std::uint64_t slot; std::uint32_t offset,size; };
    static_assert(sizeof(Row)==16);
    struct Cue {
        std::vector<std::uint8_t> bytes;
        champions::platform::StereoStream start;
    };
    struct Playlist { Cue cues[2]; unsigned count{}; };
    std::ifstream bank;
    std::vector<Row> rows;
    std::shared_ptr<Playlist> pending,current;
    std::atomic<unsigned> revision{};
    unsigned playing{},index{};
    std::size_t at{};
    champions::platform::StereoStream stream;
    void publish(std::shared_ptr<Playlist> next){
        std::atomic_store(&pending,std::move(next));
        ++revision;
    }
public:
    bool load(std::ifstream file){
        file.seekg(0,std::ios::end);
        const std::streamoff length=file.tellg();
        file.seekg(0);
        char magic[4];
        unsigned count{};
        if(!file.read(magic,4) || std::memcmp(magic,"CMX1",4) ||
           !file.read(reinterpret_cast<char*>(&count),4) || !count || count>160)return false;
        std::vector<Row> table(count);
        if(!file.read(reinterpret_cast<char*>(table.data()),count*sizeof(Row)))return false;
        for(auto r:table)
            if(!r.slot || r.offset<8+count*sizeof(Row) || !r.size || r.size%2048 ||
               r.size>8*1024*1024 || std::streamoff(r.offset)+r.size>length)return false;
        bank=std::move(file);
        rows=std::move(table);
        return true;
    }
    void stop(){publish(nullptr);}
    void select(std::uint64_t slot){
        auto list=std::make_shared<Playlist>();
        for(auto row:rows){
            if(row.slot!=slot)continue;
            if(list->count==2){stop();return;}
            auto& cue=list->cues[list->count++];
            cue.bytes.resize(row.size);
            bank.clear();
            bank.seekg(row.offset);
            if(!bank.read(reinterpret_cast<char*>(cue.bytes.data()),row.size) ||
               !cue.start.open(cue.bytes,1024,true)){
                std::fprintf(stderr,"[campaign] Invalid level music, rebuild CON\n");
                stop();return;
            }
        }
        if(!list->count){stop();return;}
        std::fprintf(stderr,"[campaign] level music %.8s cues=%u\n",reinterpret_cast<const char*>(&slot),list->count);
        publish(std::move(list));
    }
    void render(std::span<std::int16_t> stereo){
        auto next=revision.load();
        if(next!=playing){
            current=std::atomic_load(&pending);
            playing=next;index=0;at=0;
            if(current)stream=current->cues[0].start;
        }
        if(!current)return;
        while(stereo.size()>=2){
            auto n=stream.read(stereo);
            // Short ramps at loop boundaries. Leave headroom for speech and effects.
            for(std::size_t i=0;i<n;++i,++at){
                int gain=int(std::min<std::size_t>({at,stream.frames-at,24000}));
                for(unsigned c=0;c<2;++c)stereo[2*i+c]=stereo[2*i+c]*gain/96000;
            }
            stereo=stereo.subspan(2*n);
            if(at==stream.frames){
                index=(index+1)%current->count;
                stream=current->cues[index].start;
                at=0;
            }
        }
    }
};
inline LevelMusic levelMusic;
}
