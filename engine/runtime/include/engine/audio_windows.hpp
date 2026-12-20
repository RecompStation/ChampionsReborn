#pragma once

#include "engine/music.hpp"
#include "engine/read_ahead.hpp"
#include <array>
#include <cstring>
#include <type_traits>

namespace engine::audio {

// The owner pumps requests and publishes complete windows between mix batches.
// Playback only inspects the owner's slots. Reader and decoder run on the
// existing FIFO worker. A source number identifies immutable content.
template<std::size_t Frames, class Metadata, std::size_t Slots = 4>
class StereoWindows {
public:
    static constexpr std::size_t framesPerWindow=Frames, windowSlots=Slots;
    struct Key {
        unsigned source{};
        std::uint64_t index{};
        bool operator==(const Key&) const = default;
    };
    struct Window {
        Metadata metadata{};
        std::array<std::int16_t, Frames> pcm[2]{};
        std::size_t valid{};
    };
    static_assert(Frames && Slots && std::is_trivially_copyable_v<Window>);
    // Published slots, charged queue slots (including current or obsolete
    // output), one worker scratch and one result being published.
    static constexpr auto payloadBound = (2*Slots+2)*sizeof(Window);
private:
    using Queue = io::ReadAhead<Key,Slots>;
    struct Entry { Key key{}; Window data{}; std::uint64_t used{}; };
    std::array<Entry,Slots> cache{};
    std::uint64_t clock{};
    Queue queue;

    Entry* find(Key key) {
        for (auto& e : cache)
            if (e.used && e.key == key) return &e;
        return nullptr;
    }
public:
    template<class Decoder>
    explicit StereoWindows(Decoder decode)
        : queue(sizeof(Window), [decode=std::move(decode)](Key key, auto& bytes, auto) mutable {
            Window window{};
            if (!decode(key,window) || !window.valid || window.valid>Frames) return false;
            bytes.resize(sizeof window);
            std::memcpy(bytes.data(),&window,sizeof window);
            return true;
        }) {}

    bool request(Key key) {
        if (auto e=find(key)) {
            e->used=++clock;
            return true;
        }
        return queue.request(key);
    }
    std::size_t publish() {
        std::size_t taken=0;
        while (taken<Slots) {
            auto result=queue.take();
            if (!result) break;
            ++taken;
            if (!result->valid) continue;
            auto& slot=*std::min_element(cache.begin(),cache.end(),
                [](const Entry& a,const Entry& b){return a.used<b.used;});
            slot.key=result->key;
            std::memcpy(&slot.data,result->bytes.data(),sizeof(Window));
            slot.used=++clock;
        }
        return taken;
    }
    void cancel() {
        queue.cancel();
        for (auto& e:cache) e.used=0;
    }
    bool seek(Key key) {
        cancel();
        return request(key);
    }
    std::size_t residentBytes() const {
        std::size_t bytes=0;
        for (const auto& e:cache) if (e.used) bytes+=sizeof(Window);
        return bytes;
    }
    // The borrowed view expires on publication or cancellation.
    const Window* get(Key key) {
        auto e=find(key);
        if (!e) return nullptr;
        e->used=++clock;
        return &e->data;
    }
    // No retained spans across an eviction. A miss leaves output untouched
    // so the caller can choose silence or another provider for this interval.
    static bool play(const Window& w, unsigned channel, std::size_t offset,
                     std::span<std::int16_t> out) {
        if (channel>1 || w.valid>Frames || offset>=w.valid || out.size()>w.valid-offset) return false;
        CueSource player;
        player.transition({std::span(w.pcm[channel]).first(w.valid),false});
        if (!player.commitTransition(offset)) return false;
        player(out);
        return true;
    }
};
} // namespace engine::audio
