#pragma once
#include "engine/music.hpp"
#include <array>
#include <limits>

namespace engine::audio {

// Single audio owner. Apply commands between batches. Clip storage must stay
// alive through playback. External providers submit already available PCM.
template<std::size_t Capacity>
class VoiceMixer {
    static_assert(Capacity > 0 && Capacity <= 1024);
public:
    using Pair = std::int32_t[2];
    struct Id {
        std::size_t slot = Capacity;
        std::uint64_t generation{};
        explicit operator bool() const { return slot < Capacity; }
    };
    struct Route {
        // Signed Q15 coefficients. Channels may independently send to effects.
        int left=32768, right=32768;
        bool directLeft=true, directRight=true, sendLeft=false, sendRight=false;
        int sendGain=32768; // unity preserves existing authored sends
        static Route pan(int gain, int balance) {
            gain=std::clamp(gain,0,32768);
            balance=std::clamp(balance,-32768,32768);
            return {gain*(32768-std::max(0,balance))/32768,
                    gain*(32768+std::min(0,balance))/32768};
        }
    };
private:
    struct Slot {
        CueSource source;
        Route route;
        std::uint64_t generation{};
        unsigned priority{};
        bool active{}, paused{}, external{};
    };
    std::array<Slot,Capacity> slots{};
    std::uint64_t serial{};
    Slot* lookup(Id id) {
        if (!id) return nullptr;
        auto& s=slots[id.slot];
        return s.active && s.generation==id.generation ? &s : nullptr;
    }
    Id allocate(unsigned priority, bool external, Route route) {
        if (serial==std::numeric_limits<std::uint64_t>::max()) return {};
        std::size_t index=Capacity;
        for (std::size_t i=0;i<Capacity;++i) {
            auto& s=slots[i];
            if (!s.active) { index=i; break; }
            if (s.priority>=priority) continue;
            if (index==Capacity || s.priority<slots[index].priority ||
                (s.priority==slots[index].priority && s.generation<slots[index].generation))
                index=i;
        }
        if (index==Capacity) return {};
        slots[index]={ {},route,++serial,priority,true,false,external };
        return {index,serial};
    }
    // Accumulate at full precision. Saturate only at the final PCM sink.
    static void add(std::int32_t sample,const Route& r,Pair& dry,Pair& wet) {
        const int l=sample*std::clamp(r.left,-32768,32768)>>15;
        const int h=sample*std::clamp(r.right,-32768,32768)>>15;
        if (r.directLeft) dry[0]+=l;
        if (r.directRight) dry[1]+=h;
        const auto send=std::clamp(r.sendGain,0,32768);
        if (r.sendLeft) wet[0]+=(l*send)>>15;
        if (r.sendRight) wet[1]+=(h*send)>>15;
    }
public:
    static std::int16_t output(std::int32_t value) {
        return static_cast<std::int16_t>(std::clamp(value,-32768,32767));
    }
    Id start(CueSource::Cue clip, unsigned priority, Route route={}) {
        if (clip.pcm.empty()) return {};
        auto id=allocate(priority,false,route);
        if (id) slots[id.slot].source.start(clip);
        return id;
    }
    Id external(unsigned priority) { return allocate(priority,true,{}); }
    bool stop(Id id) {
        if (auto s=lookup(id)) { *s={}; return true; }
        return false;
    }
    bool pause(Id id,bool paused) {
        if (auto s=lookup(id)) { s->paused=paused; return true; }
        return false;
    }
    bool route(Id id,Route value) {
        if (auto s=lookup(id)) { s->route=value; return true; }
        return false;
    }
    void clear() { slots={}; } // keep serial so stale commands cannot reach new voices

    // False means no contribution was written. The provider can fall back
    // for the entire batch. A paused voice consumes the command silently.
    bool submit(Id id,std::span<const std::int32_t> mono,
                std::span<Pair> dry,std::span<Pair> wet) {
        auto s=lookup(id);
        if (!s || !s->external || mono.size()>dry.size() || mono.size()>wet.size()) return false;
        if (!s->paused)
            for (std::size_t i=0;i<mono.size();++i)
                add(output(mono[i]),s->route,dry[i],wet[i]);
        return true;
    }
    bool render(std::span<Pair> dry,std::span<Pair> wet) {
        if (dry.size()!=wet.size()) return false;
        for (auto& s:slots) {
            if (!s.active || s.external || s.paused) continue;
            std::int16_t buf[32];
            for (std::size_t i=0;i<dry.size() && s.source.active();) {
                const auto n=std::min<std::size_t>(32,dry.size()-i);
                s.source({buf,n});
                for (std::size_t j=0;j<n;++j) add(buf[j],s.route,dry[i+j],wet[i+j]);
                i+=n;
            }
            if (!s.source.active()) s={};
        }
        return true;
    }
};
} // namespace engine::audio
