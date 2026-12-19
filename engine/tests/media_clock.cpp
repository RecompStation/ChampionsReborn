#include "engine/media_clock.hpp"
#include "engine/audio_windows.hpp"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <thread>

using namespace engine::media;
constexpr Time ms=second/1000;

int main() {
    using Cache=engine::audio::StereoWindows<480,unsigned,3>;
    Cache cache([](Cache::Key key, Cache::Window& window){
        window.valid=480;
        for (unsigned i=0;i<480;++i)
            window.pcm[0][i]=static_cast<std::int16_t>((key.index*480+i)%997);
        return true;
    });
    auto consume=[&](Time index) {
        Cache::Key key{1,index};
        assert(cache.request(key));
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
        while (!cache.get(key)) {
            cache.publish();
            assert(std::chrono::steady_clock::now()<deadline);
            std::this_thread::yield();
        }
        std::int16_t buffer[480];
        assert(Cache::play(*cache.get(key),0,0,buffer));
        for (unsigned i=0;i<480;++i) assert(buffer[i]==int((index*480+i)%997));
    };
    assert(timestamp(30000ull*1001,30000)==1001*second);
    assert(timestamp(48000,48000)==second && timestamp(1,0)==engine::timing::never);
    Clock clock;
    auto epoch=clock.seek(0,0);
    constexpr unsigned durations[]={17,41,23,50,33};
    constexpr unsigned jitter[]={4,9,13,5,11,7};
    Time host=0, audio=0, pts=0, worst=0;
    unsigned presented=0, skipped=0, index=0;
    for (unsigned poll=0;poll<1200;++poll) {
        host+=jitter[poll%6]*ms;
        // A delayed video poll with the audio device still advancing.
        if (poll==503) host+=173*ms;
        while (audio+480<=host*48000/second) {
            consume(audio/480);
            audio+=480;
        }
        auto cursor=timestamp(audio,48000);
        auto before=clock.position();
        clock.advance(host,AudioPosition{epoch,cursor});
        auto now=clock.position();
        assert(now>=before);
        worst=std::max(worst,std::max(now,cursor)-std::min(now,cursor));
        for (;;) {
            Time end=pts+durations[index%5]*ms;
            Frame frame{epoch,pts,end};
            auto choice=clock.select(frame);
            if (choice==Decision::wait) {assert(pts>now);break;}
            if (choice==Decision::discard) {assert(end<=now);++skipped;}
            else {
                assert(pts<=now && now<end);
                assert(clock.select(frame)==Decision::discard);
                ++presented;
            }
            pts=end;
            ++index;
        }
    }
    assert(worst<=14*ms && presented>250 && skipped>=3 && skipped<10);
    std::printf("Variable PTS: %u shown, %u expired, max cursor difference %llu us\n",
                presented,skipped,static_cast<unsigned long long>(worst/1000));

    clock.pause(host,true);
    const auto held=clock.position();
    host+=8*second;
    clock.advance(host,AudioPosition{epoch,held+second});
    assert(clock.position()==held && clock.select({epoch,held+1,held+ms})==Decision::wait);
    clock.pause(host,false);
    clock.advance(host+ms);
    assert(clock.position()==held+ms);
    host+=ms;

    const auto old=epoch;
    epoch=clock.seek(host,second);
    cache.cancel();
    consume(100);
    assert(clock.select({old,second,2*second})==Decision::discard);
    assert(clock.select({epoch,second,second})==Decision::discard);
    assert(clock.select({epoch,second-ms,second+ms})==Decision::present);
    clock.advance(host+10*ms,AudioPosition{old,99*second});
    assert(clock.position()==second+10*ms && !clock.followingAudio());
    clock.advance(host+20*ms,AudioPosition{epoch,second+20*ms});
    assert(clock.followingAudio());
    clock.advance(host+200*ms,AudioPosition{epoch,second+20*ms});
    assert(!clock.followingAudio() && clock.position()==second+200*ms);
    // A returning source well ahead can only slew the timeline by 4 ms.
    clock.advance(host+220*ms,AudioPosition{epoch,second+500*ms});
    assert(clock.position()==second+224*ms);
    clock.advance(host+210*ms);
    assert(clock.position()==second+224*ms);
    // Reacquisition converges without a jump, even when the audio clock
    // is well ahead. Repeat with a late audio cursor after a paused seek.
    host+=220*ms;
    for (unsigned i=1;i<=120;++i) {
        auto before=clock.position();
        clock.advance(host+i*10*ms,AudioPosition{epoch,second+(500+i*10)*ms});
        assert(clock.position()-before<=12500*1000);
    }
    host+=1200*ms;
    assert(clock.position()==second+1700*ms);
    clock.pause(host,true);
    epoch=clock.seek(host,5*second);
    assert(clock.select({epoch,5*second,6*second})==Decision::wait);
    clock.pause(host+second,false);
    host+=second;
    for (unsigned i=1;i<=50;++i) {
        auto before=clock.position();
        clock.advance(host+i*10*ms,AudioPosition{epoch,5*second-100*ms+i*10*ms});
        assert(clock.position()-before>=7500*1000);
    }
    assert(clock.position()==5*second+400*ms);
    host+=500*ms;
    epoch=clock.seek(host+220*ms,0);
    clock.advance(host+500*ms);
    assert(clock.position()==280*ms && !clock.followingAudio());
    assert(clock.select({epoch,0,10*ms})==Decision::discard);
    assert(clock.select({epoch,300*ms,320*ms})==Decision::wait);
    std::puts("Pause, seek, stale frame/audio rejection and missing media passed");
}
