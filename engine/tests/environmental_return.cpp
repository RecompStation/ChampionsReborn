#include "engine/environmental_return.hpp"
#include "engine/spatial_audio.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace engine::audio;
using Mixer=VoiceMixer<2>;
using Pair=Mixer::Pair;
static_assert(sizeof(EnvironmentalReturn)<=32768);

int main() {
    EnvironmentalReturn fx;
    Mixer mixer;
    SpatialScene<2> scene(mixer);
    auto epoch=scene.begin({},true);
    const std::int16_t impulse[]{30000};
    auto voice=mixer.start({impulse,false},1);
    assert(scene.place(epoch,voice,{{-1,0,0},1,10,1,1,false},{}));
    fx.set(32768,28672);
    long long energy[5]{};
    int first=-1;
    bool stereo=false;
    for(int i=0;i<48000*5;i+=64) {
        Pair mix[64]{},send[64]{};
        assert(mixer.render(mix,send));
        assert(fx.process(mix,send));
        for(int j=0;j<64;++j) {
            if(mix[j][0] && first<0) first=i+j;
            stereo|=mix[j][1]!=0;
            energy[(i+j)/48000]+=std::abs(mix[j][0])+std::abs(mix[j][1]);
        }
    }
    assert(first==1153 && stereo && energy[0]>energy[1] && energy[1]>0 && !energy[4]);
    std::printf("return bytes=%zu first=%d absolute sums=%lld %lld %lld %lld %lld\n",
        sizeof(fx),first,energy[0],energy[1],energy[2],energy[3],energy[4]);

    fx.reset();
    const std::int16_t tone[]{24000,-17000,12000};
    for(int i=0;i<2;++i) {
        auto id=mixer.start({tone,true},1);
        assert(scene.place(epoch,id,{{0,0,0},0,10,1,1,true},{}));
    }
    EnvironmentalReturn split;
    bool changed=false;
    for(int block=0;block<4000;++block) {
        Pair mix[64]{},send[64]{},copy[64]{},dry[64]{};
        assert(mixer.render(mix,send));
        assert(send[0][0]==mix[0][0] && mix[0][0]!=0);
        std::memcpy(copy,mix,sizeof mix);
        std::memcpy(dry,mix,sizeof mix);
        if(block==50 || block==3500) { fx.set(50000,50000); split.set(50000,50000); }
        if(block==2000) { fx.set(8192,12000); split.set(8192,12000); }
        if(block==3000) { fx.set(0,0); split.set(0,0); }
        assert(!fx.process(mix,std::span(send).first(63)));
        assert(fx.process(mix,send));
        assert(split.process(std::span(copy).first(17),std::span(send).first(17)));
        assert(split.process(std::span(copy).subspan(17),std::span(send).subspan(17)));
        assert(!std::memcmp(mix,copy,sizeof mix));
        bool wet=std::memcmp(mix,dry,sizeof mix)!=0;
        if(block<50 || (block>=3008 && block<3518)) assert(!wet);
        changed|=wet;
    }
    assert(changed);
    // With feedback off and both delay pairs filled by a constant send,
    // the return follows the level ramp exactly, independent of the dry bus.
    EnvironmentalReturn ramp;
    ramp.set(32768,0);
    Pair input[1]{{32768,32768}};
    for(int i=0;i<2000;++i) {
        Pair out[1]{};
        assert(ramp.process(out,input));
    }
    ramp.set(-1,-1);
    for(int i=1;i<=512;++i) {
        Pair out[1]{{100,-100}};
        assert(ramp.process(out,input));
        assert(out[0][0]==100+16384-32*i && out[0][1]==-100+16384-32*i);
    }
    // Extreme accumulated sends and dry sums must saturate without wrapping.
    ramp.set(32768,0);
    Pair extreme[1]{{INT32_MAX,INT32_MIN}};
    for(int i=0;i<2100;++i) {
        Pair out[1]{{INT32_MAX,INT32_MIN}};
        assert(ramp.process(out,extreme));
        assert(out[0][0]==INT32_MAX && out[0][1]==INT32_MIN);
    }
    scene.begin({},true);
    fx.reset();
    fx.set(32768,25000);
    for(int i=0;i<64;++i) {
        Pair mix[64]{},send[64]{};
        assert(mixer.render(mix,send) && fx.process(mix,send));
        for(auto& pair:mix) assert(!pair[0] && !pair[1]);
    }
    std::puts("Spatial impulse, sustained bypass, parameter ramps, partition and teardown passed");
}
