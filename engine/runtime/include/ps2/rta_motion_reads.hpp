#pragma once
#include "champions/content.hpp"
#include "engine/read_ahead.hpp"
#include "ps2/os.hpp"
#include "ps2/system.hpp"
#include <memory>

namespace ps2::scene {
// Only the worker accesses the stream. The validated index belongs to the
// mounted import for the lifetime of the runner, independent of a scene.
struct MotionSource {
    std::filesystem::path dir;
    champions::content::Library library;
    bool attempted{};
    bool open(){
        if(!attempted){
            attempted=true;
            std::ifstream index(dir/"native.idx",std::ios::binary);
            char head[40];
            if(index.read(head,40) && !std::memcmp(head,"RTAIDX11",8)){
                champions::content::Library candidate;
                if(candidate.open(dir/"native.pack",head+8,true))library=std::move(candidate);
            }
        }
        return !library.entries.empty();
    }
    bool read(champions::content::Key key,champions::content::Bytes& out,std::size_t limit){
        if(!open())return false;
        auto it=library.entries.find(key);
        if(it==library.entries.end() || it->second.size>limit)return false;
        champions::content::Blob blob;
        if(!library.read(key,blob))return false;
        out=std::move(blob.bytes);
        return true;
    }
};

class MotionReads {
    using Key=champions::content::Key;
    using Queue=engine::io::ReadAhead<Key,16>;
    struct Ready {Key key{};champions::content::Blob blob;};
    Ready ready[16]{};
    unsigned cursor{};
    bool started{};
    std::unique_ptr<Queue> queue;
    Key area{},tick{},restore{};
public:
    // Called before scene evaluation. Never publish while a pose is being
    // sampled or while the caller holds a pointer into the decoded cache.
    template<class Cache>
    void begin(Key zone,Key frame,Key epoch,Cache& clips){
        if(!started){
            started=true;
            if(os::env("RTA_CONTENT")=="0")return;
            try{
                auto source=std::make_shared<MotionSource>();
                source->dir=os::path(g_options.game_dir);
                queue=std::make_unique<Queue>(512u<<10,
                    [source](Key key,auto& bytes,std::size_t limit){return source->read(key,bytes,limit);});
            }catch(const std::system_error&){return;}
        }
        if(!queue)return;
        if(zone!=area || frame!=tick+1 || epoch!=restore){
            queue->cancel();
            for(auto& r:ready)r={};
            for(auto& c:clips)c={};
            cursor=0;
        }
        area=zone;tick=frame;restore=epoch;
        for(unsigned n=0;n<4;++n){
            auto result=queue->take();
            if(!result)break;
            if(!result->valid)continue;
            auto& target=ready[cursor++%std::size(ready)];
            target={result->key,{std::move(result->bytes),0}};
            // Retry using live relocated bytes on next use. Never retain a
            // guest pointer or assume that an old address still owns a clip.
            for(auto& c:clips)if(c.waiting==result->key)c={};
        }
    }
    bool resolve(const champions::content::Clip& source,champions::animation::Rig& decoded,Key& waiting){
        if(!queue)return false;
        for(unsigned i=0;i<256;++i){
            auto key=source.variant(i);
            auto hit=std::find_if(std::begin(ready),std::end(ready),[&](auto& r){return r.key==key;});
            if(hit==std::end(ready)){
                if(queue->request(key))waiting=key;
                return false;
            }
            hit->blob.cursor=0;
            if(source.restore(hit->blob,decoded))return true;
        }
        return false;
    }
};
}
