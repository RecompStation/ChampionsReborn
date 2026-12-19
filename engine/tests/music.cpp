#include "engine/audio_windows.hpp"
#include "engine/spatial_audio.hpp"
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <future>
#include <stdexcept>

namespace {
using Windows = engine::audio::StereoWindows<32,unsigned,3>;

void streaming() {
    using namespace std::chrono_literals;
    const auto owner = std::this_thread::get_id();
    std::promise<void> entered, release;
    auto gate = release.get_future();
    std::atomic<unsigned> reads{};
    Windows windows([&](Windows::Key k, Windows::Window& w) {
        assert(std::this_thread::get_id() != owner);
        const auto serial = ++reads;
        if (serial == 1) {
            entered.set_value();
            gate.wait();
        }
        if (k.source == 99) throw std::runtime_error("I/O failure");
        if (k.source == 98) return false;
        w.metadata = serial;
        w.valid = 32;
        for (unsigned c=0; c<2; ++c)
            for (unsigned i=0; i<32; ++i)
                w.pcm[c][i] = static_cast<std::int16_t>(k.source*1000 + c*100 + (32*k.index+i)%97);
        return true;
    });
    auto wait = [&](std::size_t count) {
        auto deadline = std::chrono::steady_clock::now()+5s;
        for (std::size_t n=0; n<count;) {
            n+=windows.publish();
            assert(std::chrono::steady_clock::now()<deadline);
            std::this_thread::yield();
        }
    };
    assert(windows.request({1,0}));
    assert(entered.get_future().wait_for(5s)==std::future_status::ready);
    assert(windows.request({1,1}));
    assert(windows.request({1,2}));
    assert(!windows.request({2,0}));
    for (int tick=0;tick<600;++tick) {
        assert(!windows.get({1,0}));
        assert(!windows.publish());
    }
    assert(windows.seek({1,0})); // same key while the original read is outstanding
    assert(windows.request({2,0}));
    release.set_value();
    wait(2);
    auto a=windows.get({1,0}), b=windows.get({2,0});
    assert(a && b && a->metadata==2 && b->metadata==3 && !windows.get({1,1}));
    std::array<std::int16_t,8> out{};
    assert(Windows::play(*a,0,28,std::span(out).first(4)));
    assert(Windows::play(*b,0,0,std::span(out).last(4)));
    assert((out==std::array<std::int16_t,8>{1028,1029,1030,1031,2000,2001,2002,2003}));
    assert(!Windows::play(*a,0,31,out) && out.back()==2003);
    windows.cancel();
    assert(!windows.get({1,0}) && !windows.get({2,0}));
    assert(windows.request({98,0}) && windows.request({99,0}) && windows.request({1,0}));
    wait(3);
    assert(!windows.get({98,0}) && !windows.get({99,0}));
    assert(Windows::play(*windows.get({1,0}),0,28,std::span(out).first(4)));
    assert(out[0]==1028 && out[3]==1031);

    for (unsigned length : {8u, 2048u}) {
        windows.cancel();
        std::size_t peak=0;
        for (unsigned i=0;i<length;++i) {
            assert(windows.request({3,i}));
            wait(1);
            auto w=windows.get({3,i});
            assert(w && Windows::play(*w,1,0,out));
            assert(out[0]==3100+int((32*i)%97));
            peak=std::max(peak,windows.residentBytes());
        }
        assert(peak==3*sizeof(Windows::Window));
        std::printf("%u frames, peak ready bytes %zu, payload bound %zu\n",
                    length*32,peak,Windows::payloadBound);
    }
}
}

void voices() {
    using Mixer=engine::audio::VoiceMixer<3>;
    Mixer mixer;
    const std::int16_t loud[]{30000,-30000,2000};
    const std::int16_t speech[]{10000,-10000,10000};
    auto a=mixer.start({loud,true},1);
    auto b=mixer.start({loud,true},1);
    auto c=mixer.start({speech,true},5,Mixer::Route::pan(16384,32768));
    assert(a && b && c && !mixer.start({speech,false},1));
    Mixer::Pair dry[2]{},wet[2]{};
    assert(mixer.render(dry,wet));
    assert(dry[0][0]==60000 && dry[0][1]==65000 && wet[0][0]==0);
    assert(Mixer::output(dry[0][1])==32767 && Mixer::output(dry[1][0])==-32768);

    // Strictly higher priority replaces the oldest of the lowest group.
    auto d=mixer.start({speech,false},3,{32768,16384,false,false,true,true});
    assert(d.slot==a.slot && d.generation!=a.generation);
    assert(!mixer.stop(a) && !mixer.pause(a,true) && !mixer.route(a,{}));
    assert(mixer.pause(b,true) && mixer.stop(c));
    Mixer::Pair silent[2]{},send[2]{};
    assert(mixer.render(silent,send));
    assert(!silent[0][0] && !silent[0][1] && send[0][0]==10000 && send[1][1]==-5000);
    assert(mixer.pause(b,false) && mixer.route(b,Mixer::Route::pan(32768,-32768)));
    assert(mixer.render(silent,send));
    assert(silent[0][0]==2000 && silent[1][0]==30000 && !silent[0][1]);
    assert(!mixer.stop(d)); // one shot ended
    auto external=mixer.external(2);
    assert(external.slot==d.slot);
    const std::int32_t ready[]{800,-800};
    Mixer::Pair main[2]{},fx[2]{};
    assert(!mixer.submit(d,ready,main,fx));
    assert(!mixer.submit(external,ready,std::span(main).first(1),fx));
    assert(!main[0][0] && !fx[0][0]);
    assert(mixer.route(external,{16384,32768,true,false,false,true}));
    assert(mixer.submit(external,ready,main,fx));
    assert(main[0][0]==400 && main[1][1]==0 && fx[0][0]==0 && fx[1][1]==-800);
    mixer.clear();
    auto fresh=mixer.external(2);
    assert(fresh.slot==external.slot && !mixer.stop(external) && !mixer.stop(b));
    assert(!mixer.submit(external,ready,main,fx) && main[0][0]==400);
    assert(mixer.stop(fresh));
    std::puts("Voice concurrency, priority, reuse, routing, clipping and teardown passed");
}

void spatial() {
    using namespace engine::audio;
    using Mixer=VoiceMixer<3>;
    Mixer mixer;
    auto ui=mixer.external(1);
    auto id=mixer.external(1);
    SpatialScene<3> world(mixer);
    const auto scene=world.begin({},true);
    const Mixer::Route authored{8192,16384,false,true,true,false};
    const std::int32_t pulse[]{16000};
    auto check=[&](Mixer::Id voice,int l,int r,int sendL,int sendR) {
        Mixer::Pair dry[1]{},wet[1]{};
        assert(mixer.submit(voice,pulse,dry,wet));
        assert(dry[0][0]==l && dry[0][1]==r);
        assert(wet[0][0]==sendL && wet[0][1]==sendR);
    };
    Emitter source{{-2,0,0},2,10,1,0.25f};
    auto move=[&](AudioPoint p) {
        source.position=p;
        assert(world.place(scene,id,source,authored));
    };
    move({-2,0,0}); check(id,16000,0,4000,0);
    move({0,0,0}); check(id,16000,16000,4000,4000);
    move({6,0,0}); check(id,0,8000,0,2000);
    assert(world.listen(scene,{{},{-2,0,0}},true));
    check(id,8000,0,2000,0);
    assert(world.listen(scene,{{},{0,1,0}},true));
    check(id,8000,8000,2000,2000);
    assert(world.listen(scene,{{6,0,0},{0,1,0}},true));
    check(id,16000,16000,4000,4000);
    move({6,10,0}); check(id,0,0,0,0);
    move({6,0,1e30f}); check(id,0,0,0,0);
    source.direct=false;
    move({6,2,0}); check(id,0,0,0,4000);
    assert(world.listen(scene,{},false));
    check(id,0,8000,4000,0);
    assert(world.listen(scene,{{},{0,0,0}},true));
    check(id,0,8000,4000,0);
    assert(world.listen(scene,{},true));
    move({std::numeric_limits<float>::infinity(),0,0});
    check(id,0,8000,4000,0);
    source.farDistance=source.nearDistance;
    move({0,0,0}); check(id,0,8000,4000,0);
    check(ui,16000,16000,0,0);

    const auto next=world.begin({},true);
    assert(!mixer.stop(id));
    auto fresh=mixer.external(1);
    assert(fresh.slot==id.slot);
    assert(!world.listen(scene,{},false));
    assert(!world.place(scene,fresh,source,authored));
    assert(!world.place(next,id,source,authored));
    check(fresh,16000,16000,0,0);

    const std::int16_t tone[]{12000,-12000};
    auto sound=mixer.start({tone,true},1);
    assert(world.place(next,sound,{{1,0,0},1,2,0.5f,0.5f},{}));
    Mixer::Pair dry[2]{},wet[2]{};
    assert(mixer.render(dry,wet));
    assert(dry[0][0]==0 && dry[0][1]==6000 && wet[1][1]==-3000);
    assert(mixer.stop(sound));
    auto replacement=mixer.external(1);
    assert(replacement.slot==sound.slot);
    world.begin({},true);
    check(replacement,16000,16000,0,0);
    check(ui,16000,16000,0,0);
    std::puts("Spatial movement, rotation, attenuation, sends, bypass and teardown passed");
}

int main() {
    spatial();
    voices();
    streaming();
    using namespace engine::audio;
    using Player = Stream<3>;
    const std::int16_t a[]{0,100,200,100};
    const std::int16_t b[]{-100,-200};
    CueSource source;
    source.start({a,true});
    std::array<std::int16_t,6> buffer{};
    std::uint32_t phase = 0;
    Player player(buffer,phase);
    player.prime(source);
    std::array<std::int16_t,17> first{};
    assert(player.render(first,Player::unity/2,source));
    for (unsigned i=0;i<first.size();++i)
        assert(first[i] == (a[i/2%4]+a[(i+1)/2%4])/2);

    auto saved = buffer;
    auto clock = phase;
    auto cursor = source;
    std::array<std::int16_t,7> out{};
    out.fill(1);
    assert(player.render(out,0,source));
    for (auto sample : out) assert(!sample);
    assert(buffer==saved && clock==phase);
    assert(!player.render(out,4*Player::unity,source));
    assert(player.render(out,Player::unity/2,source));
    Player restored(saved,clock);
    std::array<std::int16_t,7> replay{};
    assert(restored.render(replay,Player::unity/2,cursor));
    assert(replay==out && saved==buffer && phase==clock);

    // Already buffered samples play out. Switch at the next source end,
    // including a boundary in the middle of a refill, then drain to zero.
    source.start({a,true});
    player.prime(source);
    source.transition({b,false});
    std::array<std::int16_t,12> actual{};
    assert(player.render(actual,Player::unity,source));
    const std::array<std::int16_t,12> expected{0,100,200,100,0,100,200,100,-100,-200,0,0};
    assert(actual==expected);
    PreparedStereo prepared;
    assert(!prepared.prepare(4194305, [](unsigned, auto) { return true; }));
    assert(prepared.prepare(4, [&](unsigned lane, auto dst) {
        for (unsigned i=0; i<4; ++i) dst[i]=a[i]+lane;
        return true;
    }));
    assert(!prepared.prepare(2, [](unsigned lane, auto) { return !lane; }));
    assert(prepared.lane(1)[2]==201 && prepared.lane(2).empty());
    source.start({prepared.lane(0),true});
    source.transition({b,false});
    source.cancelTransition();
    source(out);
    assert((out==std::array<std::int16_t,7>{0,100,200,100,0,100,200}));
    source.transition({b,false});
    const auto pending = source;
    source(out);
    assert((out==std::array<std::int16_t,7>{100,-100,-200,0,0,0,0}));
    assert(!source.active());
    source = pending;
    source(replay);
    assert(replay==out);
    source.start({prepared.lane(1),false});
    assert(source.seek(1) && !source.seek(4) && source.position()==1);
    source.transition({b,true});
    source.stop();
    source(out);
    for (auto value:out) assert(value==0);
    source.start({prepared.lane(1),false});
    source.transition({a,false});
    source.transition({b,false});
    source(out);
    assert((out==std::array<std::int16_t,7>{1,101,201,101,-100,-200,0}));
    PreparedStereo second;
    assert(second.prepare(3, [](unsigned lane, auto dst) {
        dst[0] = -50; dst[1] = -100-int(lane); dst[2] = -200-int(lane);
        return true;
    }));
    for (unsigned lane=0; lane<2; ++lane) {
        source.start({prepared.lane(lane),true});
        source(std::span(out).first(2));
        source.transition({second.lane(lane),false});
        const auto checkpoint = source;
        assert(!source.commitTransition(3) && source.position()==2);
        assert(source.commitTransition(1));
        source(std::span(out).subspan(2));
        assert(out[0]==int(lane) && out[1]==100+int(lane));
        assert(out[2]==-100-int(lane) && out[3]==-200-int(lane));
        assert(!out[4] && !out[5] && !out[6]);
        source = checkpoint;
        assert(source.commitTransition(1));
        source(replay);
        assert(replay[0]==out[2] && replay[1]==out[3] && !replay[2]);
        source = checkpoint;
        source.cancelTransition();
        assert(!source.commitTransition());
        source(replay);
        assert(replay[0]==200+int(lane));
    }
    std::puts("Music stream, loop, transition, pause and restore passed");
}
