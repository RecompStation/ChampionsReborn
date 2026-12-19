#pragma once
#include "engine/voice_mixer.hpp"

namespace engine::audio {

// One owner per independent send bus, at 48 kHz. After all voice submissions,
// process once before clipping, instead of feeding that bus to another effect.
// Pass silence after voices stop to drain the tail. Reset on scene changes.
class EnvironmentalReturn {
    using Pair = VoiceMixer<1>::Pair;
    // Four unequal delays with orthogonal feedback. Each channel excites
    // two lines. The feedback matrix diffuses later echoes across stereo.
    static constexpr unsigned lengths[]{1153,1429,1699,1999};
    std::array<std::array<std::int32_t,1999>,4> lines{};
    unsigned cursor[4]{}, age{};
    int gain{}, feedback{}, targetGain{}, targetFeedback{};
    static int approach(int current,int target) noexcept {
        return current+std::clamp(target-current,-64,64);
    }
    static std::int32_t limit(std::int64_t sample) noexcept {
        return static_cast<std::int32_t>(std::clamp<std::int64_t>(sample,
            std::numeric_limits<std::int32_t>::min(),std::numeric_limits<std::int32_t>::max()));
    }
public:
    // Q15. Ramp parameter changes over at most 512 frames. Zero gain fades
    // to bypass. Use reset for immediate bypass and constant-time invalidation.
    void set(int level,int decay) noexcept {
        targetGain=std::clamp(level,0,32768);
        targetFeedback=std::clamp(decay,0,29491); // strictly below unity
    }
    void reset() noexcept {
        age=gain=feedback=targetGain=targetFeedback=0;
        for(auto& i:cursor) i=0;
    }
    bool process(std::span<Pair> mix,std::span<const Pair> sends) noexcept {
        if(mix.size()!=sends.size()) return false;
        for(std::size_t n=0;n<mix.size();++n) {
            gain=approach(gain,targetGain);
            feedback=approach(feedback,targetFeedback);
            if(!gain) {
                feedback=0;
                age=0;
                return true;
            }
            std::int64_t tap[4]{};
            for(unsigned i=0;i<4;++i)
                if(age>=lengths[i]) tap[i]=lines[i][cursor[i]];
            const auto a=tap[0]+tap[1], b=tap[0]-tap[1];
            const auto c=tap[2]+tap[3], d=tap[2]-tap[3];
            const std::int64_t diffuse[]{a+c,b+d,a-c,b-d};
            for(unsigned i=0;i<4;++i) {
                lines[i][cursor[i]]=limit(sends[n][i/2]/2 + diffuse[i]*feedback/65536);
                if(++cursor[i]==lengths[i]) cursor[i]=0;
            }
            if(age<lengths[3]) ++age;
            mix[n][0]=limit(mix[n][0]+a*gain/65536);
            mix[n][1]=limit(mix[n][1]+c*gain/65536);
        }
        return true;
    }
};
} // namespace engine::audio
