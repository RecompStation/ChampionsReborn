#pragma once
#include "engine/audio_windows.hpp"
#include "engine/voice_mixer.hpp"
#include <optional>

namespace engine::audio {

// One non-overlapping dialogue lane in output sample frames. The adapter
// supplies immutable source IDs and PCM at the output rate. Use a dedicated
// window cache per lane, and a shared mixer. Both must outlive the lane.
// All operations belong to one owner. Pump/cancel outside the mix callback.
template<class Cache, class Mixer, std::size_t Capacity=16>
class Dialogue {
    static_assert(Capacity>0);
    using Time=std::uint64_t;
    using Pair=typename Mixer::Pair;
    static constexpr auto width=Cache::framesPerWindow;
public:
    struct Cue {
        unsigned source;
        Time start, frames;
        unsigned priority{};
        typename Mixer::Route route{};
        unsigned channel{};
    };
    struct Token {
        Time epoch{}, serial{};
        bool operator==(const Token&) const = default;
        explicit operator bool() const { return serial!=0; }
    };
    enum class End { completed, interrupted };
    struct Event {
        Token token;
        unsigned source;
        Time at;
        End reason;
    };
private:
    struct Item { Cue cue{}; Time serial{}; };
    struct State {
        Time now{};
        bool paused{};
        std::array<Item,Capacity> items{};
        std::size_t count{};
        std::array<Event,Capacity> events{};
        std::size_t first{}, pending{};
    } state;
    Mixer& mixer;
    Cache& cache;
    typename Mixer::Id voice{};
    Time epoch=1, scene=1, serial{};

    void release() {
        if (voice) mixer.stop(voice);
        voice={};
    }
    void finish(End reason) {
        const auto& item=state.items[0];
        state.events[(state.first+state.pending)%Capacity]=
            {{epoch,item.serial},item.cue.source,state.now,reason};
        ++state.pending;
        release();
        for (std::size_t i=1;i<state.count;++i) state.items[i-1]=state.items[i];
        --state.count;
    }
    bool submit(const Cue& cue,Time offset,const typename Cache::Window* window,
                std::span<Pair> dry,std::span<Pair> wet) {
        std::int16_t pcm[32];
        if (!window || !Cache::play(*window,cue.channel,offset%width,{pcm,dry.size()})) return false;
        if (!voice) voice=mixer.external(cue.priority);
        if (!mixer.route(voice,cue.route)) {
            voice={};
            return false;
        }
        std::int32_t mono[32];
        std::copy_n(pcm,dry.size(),mono);
        return mixer.submit(voice,{mono,dry.size()},dry,wet);
    }
public:
    class Checkpoint {
        friend class Dialogue;
        State saved;
        Time scene;
        const Dialogue* owner;
        explicit Checkpoint(const Dialogue& d):saved(d.state),scene(d.scene),owner(&d){}
    };
    Dialogue(Mixer& bus,Cache& windows):mixer(bus),cache(windows){}
    Dialogue(const Dialogue&)=delete;
    Dialogue& operator=(const Dialogue&)=delete;
    ~Dialogue(){ release(); }

    Time now() const { return state.now; }
    Time generation() const { return epoch; }
    void pause(bool paused) { state.paused=paused; }
    Token front() const { return state.count ? Token{epoch,state.items[0].serial} : Token{}; }

    // Reserve one terminal event per accepted cue. Reject late, overlapping
    // or excess requests without changing any already scheduled audio.
    Token schedule(Time expected,Cue cue) {
        if (expected!=epoch || !cue.frames || cue.channel>1 || cue.start<state.now ||
            cue.frames>UINT64_MAX-cue.start || state.pending+state.count>=Capacity ||
            serial==UINT64_MAX) return {};
        std::size_t i=0;
        while (i<state.count && state.items[i].cue.start<cue.start) ++i;
        if (i && state.items[i-1].cue.start+state.items[i-1].cue.frames>cue.start) return {};
        if (i<state.count && cue.start+cue.frames>state.items[i].cue.start) return {};
        for (auto j=state.count;j>i;--j) state.items[j]=state.items[j-1];
        state.items[i]={cue,++serial};
        ++state.count;
        return {epoch,serial};
    }
    bool interrupt(Token token) {
        if (!token || token!=front()) return false;
        finish(End::interrupted);
        return true;
    }
    std::optional<Event> poll() {
        if (!state.pending) return {};
        const auto event=state.events[state.first];
        state.first=(state.first+1)%Capacity;
        --state.pending;
        return event;
    }
    Checkpoint save() const { return Checkpoint(*this); }
    bool restore(const Checkpoint& checkpoint) {
        if (checkpoint.owner!=this || checkpoint.scene!=scene) return false;
        release();
        cache.cancel();
        state=checkpoint.saved;
        ++epoch;
        for (auto& event:state.events) event.token.epoch=epoch;
        return true;
    }
    void cancelScene() {
        release();
        cache.cancel();
        state={};
        ++epoch;
        ++scene;
    }
    void pump() {
        cache.publish();
        // Fill only the bounded lookahead, in playback order across cues.
        std::size_t budget=Cache::windowSlots;
        for (std::size_t i=0;i<state.count && budget;++i) {
            const auto& cue=state.items[i].cue;
            const auto offset=std::max(state.now,cue.start)-cue.start;
            for (auto index=offset/width;budget && index<=(cue.frames-1)/width;++index) {
                if (!cache.request({cue.source,index})) return;
                --budget;
            }
        }
    }

    // The adapter may mix already available fallback audio only into the
    // supplied missing interval. Never wait, allocate or reenter from fallback.
    template<class Fallback>
    bool render(std::span<Pair> dry,std::span<Pair> wet,Fallback&& fallback) {
        if (dry.size()!=wet.size() || dry.size()>UINT64_MAX-state.now) return false;
        if (state.paused) return true;
        while (!dry.empty()) {
            if (!state.count) { state.now+=dry.size(); break; }
            const auto& cue=state.items[0].cue;
            std::size_t n;
            if (state.now<cue.start) {
                n=std::min<Time>(dry.size(),cue.start-state.now);
            } else {
                const auto offset=state.now-cue.start;
                n=std::min<Time>({32,dry.size(),width-offset%width,cue.frames-offset});
                const auto* window=cache.get({cue.source,offset/width});
                if (window && window->valid>offset%width)
                    n=std::min(n,window->valid-std::size_t(offset%width));
                if (!submit(cue,offset,window,dry.first(n),wet.first(n)))
                    fallback(cue,offset,dry.first(n),wet.first(n));
            }
            dry=dry.subspan(n);
            wet=wet.subspan(n);
            state.now+=n;
            if (state.now==cue.start+cue.frames) finish(End::completed);
        }
        return true;
    }
};
} // namespace engine::audio
