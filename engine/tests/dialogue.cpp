#include "engine/dialogue.hpp"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <future>

using Cache=engine::audio::StereoWindows<8,unsigned,4>;
using Mixer=engine::audio::VoiceMixer<2>;
using Lane=engine::audio::Dialogue<Cache,Mixer,3>;
using namespace std::chrono_literals;

int main() {
    std::promise<void> blocked,release;
    auto gate=release.get_future();
    Cache cache([&](Cache::Key key,Cache::Window& w) {
        if (key.source==9) { blocked.set_value(); gate.wait(); }
        if (key.source==8) return false;
        w.valid=key.source==7 && key.index==0 ? 5 : 8;
        for (unsigned c=0;c<2;++c)
            for (unsigned i=0;i<8;++i)
                w.pcm[c][i]=key.source*100+50*c+key.index*8+i;
        return true;
    });
    Mixer mixer;
    Lane lane(mixer,cache);
    auto warm=[&](Cache::Key key) {
        auto deadline=std::chrono::steady_clock::now()+5s;
        while (!cache.get(key)) {
            lane.pump();
            assert(std::chrono::steady_clock::now()<deadline);
            std::this_thread::yield();
        }
    };
    auto unexpected=[](auto&&...){ assert(false); };
    const auto epoch=lane.generation();
    auto second=lane.schedule(epoch,{2,13,4,1,{},1});
    auto first=lane.schedule(epoch,{1,2,11,1});
    assert(first && second && lane.front()==first);
    assert(!lane.schedule(epoch,{3,12,2}) && !lane.schedule(epoch,{3,2,1}));
    assert(!lane.schedule(epoch,{3,UINT64_MAX,1}));
    warm({1,0}); warm({1,1});
    Mixer::Pair dry[20]{},wet[20]{};
    for (auto& frame:dry) frame[0]=7; // an unrelated voice already mixed
    auto play=[&](unsigned begin,unsigned size) {
        assert(lane.render(std::span(dry).subspan(begin,size),
                           std::span(wet).subspan(begin,size),unexpected));
    };
    play(0,6);
    assert(lane.now()==6 && !lane.poll());
    lane.pause(true);
    const auto checkpoint=lane.save();
    play(6,5);
    assert(lane.now()==6 && dry[6][0]==7);
    lane.pause(false);
    play(6,5);
    warm({2,0});
    play(11,9);
    for (unsigned i=0;i<20;++i) {
        const int expected=i<2 || i>=17 ? 0 : i<13 ? 100+i-2 : 250+i-13;
        assert(dry[i][0]==7+expected && dry[i][1]==expected && wet[i][0]==0);
    }
    auto done=lane.poll();
    assert(done && done->token==first && done->at==13 && done->reason==Lane::End::completed);
    auto ended=lane.poll();
    assert(ended && ended->token==second && !lane.poll());

    // Restore into the middle of the first clip, then interrupt exactly at
    // a mix boundary. Neither the old token nor a late event can reach it.
    assert(lane.restore(checkpoint) && !lane.interrupt(first));
    assert(!lane.schedule(epoch,{3,18,1}));
    warm({1,0});
    Mixer::Pair tail[14]{},send[14]{};
    assert(lane.render(tail,send,unexpected) && lane.now()==6);
    lane.pause(false);
    assert(lane.render(std::span(tail).first(2),std::span(send).first(2),unexpected));
    assert(tail[0][0]==104 && tail[1][0]==105);
    auto resumed=lane.front();
    assert(lane.interrupt(resumed) && !lane.interrupt(resumed));
    const auto replacement=lane.schedule(lane.generation(),{3,8,5});
    assert(replacement && !lane.schedule(lane.generation(),{4,17,1}));
    warm({3,0}); warm({2,0});
    assert(lane.render(std::span(tail).subspan(2),std::span(send).subspan(2),unexpected));
    for (unsigned i=2;i<14;++i) {
        const int expected=i<7 ? 300+i-2 : i<11 ? 250+i-7 : 0;
        assert(tail[i][0]==expected && tail[i][1]==expected);
    }
    auto interrupted=lane.poll();
    assert(interrupted && interrupted->reason==Lane::End::interrupted &&
           interrupted->token==resumed && interrupted->at==8);
    ended=lane.poll();
    assert(ended && ended->token==replacement);
    auto restored=lane.poll();
    assert(restored && restored->token.epoch==lane.generation() && restored->at==17 && !lane.poll());

    // A pending completion survives restoring its own timeline exactly once.
    auto failed=lane.schedule(lane.generation(),{8,20,3});
    unsigned missing=0;
    auto fallback=[&](const Lane::Cue&,auto offset,auto direct,auto) {
        assert(offset==missing);
        for (auto& frame:direct) { frame[0]+=42; ++missing; }
    };
    Mixer::Pair gap[3]{},aux[3]{};
    assert(lane.render(gap,aux,fallback) && missing==3 && gap[2][0]==42);
    const auto pending=lane.save();
    ended=lane.poll();
    assert(ended && ended->token==failed && !lane.poll());
    assert(lane.restore(pending));
    auto event=lane.poll();
    assert(event && event->token.epoch!=failed.epoch && event->at==23 && !lane.poll());

    // Cancel a blocked read and an undrained event while preserving a
    // different mixer user's voice. Misses do not stall the sample clock.
    auto ui=mixer.external(1);
    auto old=lane.schedule(lane.generation(),{9,23,3});
    lane.pump();
    assert(blocked.get_future().wait_for(5s)==std::future_status::ready);
    missing=0;
    assert(lane.render(gap,aux,fallback) && missing==3 && lane.now()==26);
    lane.cancelScene();
    assert(!lane.restore(checkpoint) && !lane.interrupt(old) && !lane.poll());
    assert(lane.now()==0 && mixer.route(ui,{}));
    release.set_value();
    assert(lane.schedule(lane.generation(),{4,0,8}));
    warm({4,0});
    assert(!cache.get({9,0}));
    assert(lane.render(gap,aux,unexpected) && gap[0][0]==484);
    lane.cancelScene();
    assert(!lane.poll());

    // A short first window: only the hole is delegated. The next window
    // picks up at its original offset without repeating the initial samples.
    auto partial=lane.schedule(lane.generation(),{7,0,12});
    warm({7,1});
    Mixer::Pair joined[12]{},effects[12]{};
    unsigned calls=0;
    assert(lane.render(joined,effects,[&](const Lane::Cue&,auto offset,auto direct,auto) {
        assert(offset==5 && direct.size()==3);
        ++calls;
        for (auto& frame:direct) frame[0]+=123;
    }));
    for (int i=0;i<12;++i) {
        const bool hole=i>=5 && i<8;
        assert(joined[i][0]==(hole?123:700+i) && joined[i][1]==(hole?0:700+i));
    }
    ended=lane.poll();
    assert(calls==1 && ended && ended->token==partial && !lane.poll());

    // Full pool: fallback only, no voice stolen or duplicate completion.
    auto other=mixer.external(1);
    assert(other && lane.schedule(lane.generation(),{7,12,3}));
    missing=0;
    assert(lane.render(gap,aux,fallback) && missing==3 && lane.poll() && !lane.poll());
    assert(mixer.stop(other) && mixer.stop(ui));
    std::puts("Dialogue ordering, interruption, restore, fallback and cancellation passed");
}
