#pragma once
#include "engine/presentation.hpp"
#include <optional>

namespace engine::media {
using presentation::Time;
using presentation::second;

// Nanoseconds on a local media timeline. Convert absolute source ticks so
// fractional video rates never accumulate per-picture rounding error.
constexpr Time timestamp(Time ticks, unsigned frequency) {
    if (!frequency || ticks/frequency>timing::never/second) return timing::never;
    const auto whole=ticks/frequency*second;
    const auto fraction=ticks%frequency*second/frequency;
    return whole>timing::never-fraction ? timing::never : whole+fraction;
}
struct AudioPosition { Time epoch, pts; };
struct Frame { Time epoch, pts, end; };
enum class Decision { discard, wait, present };

// Poll on the presentation owner. Audio reports the absolute position
// entering playback, not the end of the most recently decoded buffer.
class Clock {
    Time generation{}, now{}, wall{}, anchor{}, observed{};
    bool paused{}, synced{}, shown{};
    Time last{};
    static Time sum(Time a, Time b) { return a+std::min(b,timing::never-a); }
public:
    static constexpr Time lossTimeout=second/10;
    static constexpr Time maxCorrection=second/250;
    Time epoch() const { return generation; }
    Time position() const { return now; }
    bool followingAudio() const { return synced; }
    Time seek(Time host,Time pts) {
        wall=host;
        now=pts;
        synced=shown=false;
        anchor=observed=0;
        return ++generation;
    }
    void pause(Time host,bool hold) {
        if (paused==hold) return;
        advance(host);
        paused=hold;
        synced=false;
    }
    void advance(Time host,std::optional<AudioPosition> audio={}) {
        if (!generation || host<wall) return;
        const auto elapsed=host-wall;
        wall=host;
        if (paused) return;
        if (audio && audio->epoch==generation && audio->pts!=timing::never &&
            audio->pts>anchor) {
            anchor=audio->pts;
            observed=host;
            synced=true;
        }
        if (host-observed>=lossTimeout) synced=false;
        now=sum(now,elapsed);
        if (!synced) return;
        // Slew at most 25% of elapsed time and at most 4 ms per poll.
        // A missing/stuck source therefore cannot freeze or rewind video.
        const auto limit=std::min(elapsed/4,maxCorrection);
        const auto target=sum(anchor,host-observed);
        if (target>now) now+=std::min(limit,target-now);
        else now-=std::min(limit,now-target);
    }
    // Feed ordered display timestamps, with an exclusive end from the next
    // PTS or an authored duration. Keep the last image across missing frames.
    Decision select(Frame f) {
        if (!generation || f.epoch!=generation || f.end<=f.pts ||
            (shown && f.pts<=last) || f.end<=now) return Decision::discard;
        if (paused || f.pts>now) return Decision::wait;
        shown=true;
        last=f.pts;
        return Decision::present;
    }
};
} // namespace engine::media
