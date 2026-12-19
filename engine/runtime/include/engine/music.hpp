#pragma once
#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace engine::audio {

// Immutable while playing. Preparation is producer-only, with a hard cap
// of 16 MiB of stereo PCM. Publish only after both lanes decode fully.
class PreparedStereo {
    std::vector<std::int16_t> pcm;
public:
    template<class Decoder>
    bool prepare(std::size_t frames, Decoder decode) {
        if (!frames || frames > 4u*1024*1024) return false;
        std::vector<std::int16_t> next(frames*2);
        for (unsigned i = 0; i < 2; ++i)
            if (!decode(i, std::span<std::int16_t>(next.data()+i*frames,frames))) return false;
        pcm.swap(next);
        return true;
    }
    std::span<const std::int16_t> lane(unsigned i) const {
        if (i > 1 || pcm.empty()) return {};
        const auto frames = pcm.size()/2;
        return {pcm.data()+i*frames,frames};
    }
};

// One lane. Stereo sources run two lanes on the same output clock.
// Resident clips remain owned by the producer through the last refill.
class CueSource {
public:
    struct Cue {
        std::span<const std::int16_t> pcm;
        bool repeat = false;
    };
    void start(Cue cue) { activeCue = cue; pending = {}; index = 0; }
    void stop() { start({}); }
    void cancelTransition() { pending = {}; }
    bool active() const { return index < activeCue.pcm.size() || !pending.pcm.empty() ||
                                 (activeCue.repeat && !activeCue.pcm.empty()); }
    std::size_t position() const { return index; }
    bool seek(std::size_t frame) {
        if (frame >= activeCue.pcm.size()) return false;
        index = frame;
        return true;
    }
    void transition(Cue cue) { pending = cue; }
    // An external cue can interrupt the current clip at a refill boundary.
    // Failed seeks leave both the active cursor and queued clip intact.
    bool commitTransition(std::size_t frame = 0) {
        if (frame >= pending.pcm.size()) return false;
        start(pending);
        index = frame;
        return true;
    }
    void operator()(std::span<std::int16_t> output) {
        for (auto& sample : output) {
            if (index == activeCue.pcm.size()) {
                if (!pending.pcm.empty()) start(pending);
                else if (activeCue.repeat) index = 0;
            }
            sample = index < activeCue.pcm.size() ? activeCue.pcm[index++] : 0;
        }
    }
private:
    Cue activeCue{}, pending{};
    std::size_t index = 0;
};

// Borrow a two-block PCM window, including one block of interpolation
// lookahead. The caller owns both the window and the fractional source
// clock for checkpointing. Refills must supply ready samples without I/O.
template<std::size_t Block>
class Stream {
    static_assert(Block > 0 && Block < (1u << 19));
    std::span<std::int16_t, 2 * Block> window;
    std::uint32_t& phase;
public:
    static constexpr std::uint32_t unity = 4096;
    Stream(std::span<std::int16_t, 2 * Block> pcm, std::uint32_t& offset)
        : window(pcm), phase(offset) {}

    template<class Reader>
    void prime(Reader& read) {
        phase = 0;
        read(window.template first<Block>());
        read(window.template last<Block>());
    }

    // step = source rate / output rate in Q12. A zero step pauses.
    template<class Reader>
    bool render(std::span<std::int16_t> output, std::uint32_t step, Reader&& refill) {
        constexpr auto limit = Block * unity;
        if (phase >= limit || step > limit) return false;
        if (!step) {
            std::fill(output.begin(), output.end(), 0);
            return true;
        }
        for (auto& sample : output) {
            const auto i = phase / unity;
            const int f = phase % unity;
            sample = static_cast<std::int16_t>((window[i] * (int(unity) - f) + window[i+1] * f) >> 12);
            phase += step;
            if (phase >= limit) {
                phase -= limit;
                std::copy_n(window.data() + Block, Block, window.data());
                refill(window.template last<Block>());
            }
        }
        return true;
    }
};
} // namespace engine::audio
