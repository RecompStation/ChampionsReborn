#pragma once
#include "champions/platform.hpp"
#include "engine/audio_windows.hpp"
#include "ps2/disc.hpp"
#include "ps2/os.hpp"
#include <atomic>
#include <fstream>
#include <memory>

namespace ps2::rta_music {

constexpr unsigned pagesPerWindow=4, blocks=64, frames=28;
constexpr unsigned windowFrames=pagesPerWindow*blocks*frames;
struct History { std::int32_t recent{},prior{}; };
struct PageData {
    std::array<std::uint16_t,pagesPerWindow*1024> words{};
    History initial[2];
};
using Windows=engine::audio::StereoWindows<windowFrames,PageData,6>;

inline const std::uint16_t* block(const PageData& data,unsigned channel,unsigned i) {
    return data.words.data()+((i/blocks*2+channel)*blocks+i%blocks)*8;
}
inline unsigned key(const std::uint16_t* data) {
    return (data[1] ^ (data[3]*31u) ^ (data[5]*137u)) & 4095;
}

// One private ISO handle for the worker. Disc lookup stays on the owner.
// A bounded scan validates the same fingerprint as the resident player and
// records predictor history for random access. No track-sized allocation.
class Track {
    static constexpr unsigned maxWindows=353;
    unsigned sector{},pages{},fingerprint{};
    std::array<unsigned,4096> anchors[2]{};
    History starts[maxWindows][2]{};
    std::atomic<bool> indexed{},failed{};

    bool read(std::ifstream& file,unsigned index,PageData& data) const {
        const unsigned page=index*pagesPerWindow;
        file.clear();
        file.seekg(std::streamoff(sector+page)*2048);
        return bool(file.read(reinterpret_cast<char*>(data.words.data()),
                              std::min(pages-page,pagesPerWindow)*2048));
    }
    bool scan(std::ifstream& file,PageData& data) {
        std::uint32_t hash=2166136261u;
        History state[2]{};
        for (unsigned i=0;i<windows();++i) {
            if (!read(file,i,data)) return false;
            const auto n=std::min(pages-i*pagesPerWindow,pagesPerWindow);
            for (unsigned j=0;j<n*1024;++j) {
                auto word=data.words[j];
                hash=(hash^(word&255))*16777619u;
                hash=(hash^(word>>8))*16777619u;
            }
            for (unsigned c=0;c<2;++c) {
                starts[i][c]=state[c];
                for (unsigned j=0;j<n*blocks;++j) {
                    auto src=block(data,c,j);
                    if (j%blocks==1) {
                        auto& slot=anchors[c][key(src)];
                        if (!slot) slot=(unsigned(src[6])<<16) | (i*pagesPerWindow+j/blocks+1);
                    }
                    std::int16_t scratch[frames];
                    champions::platform::decodeVag(src[0],src+1,scratch,state[c].recent,state[c].prior);
                }
            }
        }
        return hash==fingerprint;
    }
public:
    void configure(bool enabled,const char* usa,const char* europe,unsigned first,
                   unsigned palFirst,unsigned length,unsigned hash) {
        pages=0;
        indexed=false;
        failed=false;
        for (auto& table:anchors) table.fill(0);
        if (!enabled || length>maxWindows*pagesPerWindow) return;
        auto entry=disc::find(usa);
        if (!entry) {
            entry=disc::find(europe);
            first=palFirst;
        }
        if (!entry || entry->directory || entry->size/2048<first+length ||
            entry->sector>UINT32_MAX-first-length) return;
        sector=entry->sector+first;
        pages=length;
        fingerprint=hash;
    }
    unsigned windows() const { return (pages+pagesPerWindow-1)/pagesPerWindow; }
    bool enabled() const { return pages && !failed.load(); }
    bool available() const { return indexed.load() && !failed.load(); }
    unsigned anchor(unsigned channel,const std::uint16_t* data) const {
        if (!available()) return 0;
        const auto tag=anchors[channel][key(data)];
        return (tag>>16)==data[6] ? tag&65535u : 0;
    }
    bool decode(std::ifstream& file,std::uint64_t number,Windows::Window& w) {
        if (!enabled() || number>=windows()) return false;
        if (!indexed.load()) {
            if (!scan(file,w.metadata)) {
                failed=true;
                return false;
            }
            indexed=true; // immutable anchors can now be queried by the owner
        }
        const auto i=static_cast<unsigned>(number);
        if (!read(file,i,w.metadata)) {
            failed=true;
            return false;
        }
        const auto n=std::min(pages-i*pagesPerWindow,pagesPerWindow)*blocks;
        for (unsigned c=0;c<2;++c) {
            auto state=starts[i][c];
            w.metadata.initial[c]=state;
            for (unsigned j=0;j<n;++j) {
                auto src=block(w.metadata,c,j);
                champions::platform::decodeVag(src[0],src+1,w.pcm[c].data()+j*frames,
                                                state.recent,state.prior);
            }
        }
        w.valid=n*frames;
        return true;
    }
};

class Bank {
    static constexpr unsigned count=2;
    Track tracks[count];
    struct Lane {
        unsigned current=count, previous=count, position{};
        unsigned hits[count]{}, switches{}, misses{};
    } lanes[2];
    unsigned wanted[count]{};
    std::size_t peak{};
    // Destroy/join the worker before releasing any adapter state it uses.
    std::unique_ptr<Windows> stream;

    bool supply(unsigned source,unsigned channel,unsigned pos,const std::uint16_t* data,
                std::int16_t* out,std::int32_t recent,std::int32_t prior) {
        unsigned index=pos/windowFrames;
        if (index>=tracks[source].windows()) return false;
        wanted[source]=index;
        const auto* w=stream->get({source,index});
        unsigned at=pos%windowFrames;
        if (!w || at>=w->valid) return false;
        const auto* src=block(w->metadata,channel,at/frames);
        // Only loop flags differ between the asset and the driver page.
        const auto& pcm=w->pcm[channel];
        const auto start=w->metadata.initial[channel];
        if (((src[0]^data[0])&255) || std::memcmp(src+1,data+1,14) ||
            recent!=(at?pcm[at-1]:start.recent) || prior!=(at?pcm[at-2]:start.prior)) return false;
        return Windows::play(*w,channel,at,{out,frames});
    }
public:
    void cancel() {
        if (stream) stream->cancel();
        for (auto& lane:lanes) lane.current=lane.previous=count;
        for (auto& index:wanted) index=0;
    }
    void prepare(bool native,const std::string& path) {
        stream.reset();
        cancel();
        peak=0;
        for (auto& lane:lanes) lane={};
        const bool enabled=native && !path.empty() && os::env("RTA_PREPARED_MUSIC")!="0" && disc::is_open();
        tracks[0].configure(enabled,"BG/DATA/MOUTH.VAT","BG/DATA/MOUTH.PAT",
                            39463,112987,1412,0xb60a51cau);
        tracks[1].configure(enabled && os::env("RTA_HUB_MUSIC")!="0",
                            "BG/DATA/HUB.VAT","BG/DATA/HUB.PAT",2162,2162,884,0x3fd6019bu);
        if (!tracks[0].enabled() && !tracks[1].enabled()) return;
        try {
            stream=std::make_unique<Windows>([this,path,file=std::shared_ptr<std::ifstream>{}]
                (Windows::Key k,Windows::Window& out) mutable {
                    if (!file) file=std::make_shared<std::ifstream>(os::path(path),std::ios::binary);
                    return tracks[k.source].decode(*file,k.index,out);
                });
        } catch (const std::exception&) { return; }
        pump();
    }
    // Simulation safe point. Never submit, wait, or publish inside refill.
    void pump() {
        if (!stream) return;
        stream->publish();
        peak=std::max(peak,stream->residentBytes());
        for (unsigned c=0;c<count;++c) {
            if (!tracks[c].enabled()) continue;
            stream->request({c,0});
            stream->request({c,wanted[c]});
            if (wanted[c]+1<tracks[c].windows()) stream->request({c,wanted[c]+1});
        }
    }
    bool refill(unsigned channel,const std::uint16_t* data,std::int16_t* out,
                std::int32_t& recent,std::int32_t& prior) {
        if (!stream) return false;
        auto& lane=lanes[channel];
        if (lane.current==count || !supply(lane.current,channel,lane.position,data,out,recent,prior)) {
            lane.current=count;
            for (unsigned c=0;c<count;++c) {
                auto page=tracks[c].anchor(channel,data);
                if (!page) continue;
                const auto pos=((page-1)*blocks+1)*frames;
                if (!supply(c,channel,pos,data,out,recent,prior)) continue;
                lane.current=c;
                lane.position=pos;
                break;
            }
            if (lane.current==count) {
                ++lane.misses;
                return false;
            }
            if (lane.previous!=count && lane.previous!=lane.current) ++lane.switches;
            lane.previous=lane.current;
        }
        lane.position+=frames;
        recent=out[frames-1];
        prior=out[frames-2];
        ++lane.hits[lane.current];
        return true;
    }
    void report() const {
        std::fprintf(stderr,"[windows] peak=%zu bound=%zu index=%zu window=%zu\n",
                     peak,Windows::payloadBound,sizeof tracks,sizeof(Windows::Window));
        for (const auto& lane:lanes)
            std::fprintf(stderr,"[prepared] available=%d/%d menu=%u hub=%u changes=%u fallback=%u\n",
                         int(tracks[0].available()),int(tracks[1].available()),
                         lane.hits[0],lane.hits[1],lane.switches,lane.misses);
    }
};
inline Bank bank;
} // namespace ps2::rta_music
