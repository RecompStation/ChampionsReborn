// C++20 standalone scheduler checks. No window or game runtime.
#include "engine/timing.hpp"
#include "engine/presentation.hpp"
#include <cassert>
#include <cmath>
using namespace engine::timing;

static void run(Rate rate,unsigned refresh){
    Scheduler sim;
    constexpr Time frequency=1000000;
    Time ticks=0,frames=0,now=0;
    assert(sim.arm(0,ticks,frequency,rate));
    // Drive a full fractional period alongside an independent display.
    const Time end=frequency*rate.denominator;
    while(now<end){
        Time display=(frames+1)*frequency/refresh;
        now=std::min(display,sim.deadline());
        if(sim.dispatch(now,display,1,[&](Time due){
            assert(!sim.pending() && due==now);
            ++ticks;
            assert(due==ticks*frequency*rate.denominator/rate.numerator);
            assert(sim.arm(due,ticks,frequency,rate));
        }))continue;
        assert(now==display);
        ++frames;
    }
    assert(ticks==rate.numerator);
    assert(frames+1==refresh*rate.denominator);
}

// Consume all display deadlines between two consecutive immutable snapshots.
// The host still advances exactly the same rational simulation budget.
static void independent(Rate rate,unsigned hz){
    using namespace engine::presentation;
    Clock presentation;
    Scheduler sim;
    constexpr Time cycles=294912000;
    Time anchor=0,now=0,pictures=0;
    unsigned intermediate=0;
    for(unsigned tick=0;tick<rate.numerator;++tick){
        assert(sim.arm(anchor,tick,cycles,rate));
        Time before=sim.deadline();
        assert(presentation.begin(now,hz,rate));
        Time end=now+rate.duration(tick,second);
        while(presentation.due<end){
            Time target=pictures*second/hz;
            assert(presentation.due==target && presentation.advance(target));
            assert(!presentation.advance(target));
            assert(presentation.fraction>=0 && presentation.fraction<1);
            intermediate+=presentation.fraction>0;
            ++pictures;
        }
        assert(sim.deadline()==before);
        assert(sim.dispatch(before,never,0,[&](Time t){anchor=t;}));
        now=end;
    }
    assert(pictures==Time(hz)*rate.denominator && intermediate);
    assert(anchor==cycles*rate.denominator);
    assert(presentation.advance(now+second) && presentation.fraction==1);
    assert(!presentation.advance(now+second*2));
    presentation.reset();
    assert(!presentation.advance(now+second*3));
}

static void uncapped(Rate rate){
    using namespace engine::presentation;
    Clock clock;
    const auto end=rate.duration(0,second);
    assert(clock.begin(0,Clock::uncapped,rate));
    for(Time now=0;now<end;now+=second/1000){
        assert(clock.advance(now));
        assert(!clock.advance(now));
        assert(clock.fraction==float(now)/float(end));
    }
    assert(clock.advance(end) && clock.fraction==1);
    assert(!clock.advance(end+second));
    assert(clock.begin(end,240,rate) && clock.advance(end));
    assert(!clock.advance(end+second/1000));
    assert(!clock.begin(end,0,rate));
}

int main(){
    uncapped({50,1});
    uncapped({60000,1001});
    for(unsigned hz:{90,120,144,240}){
        independent({60000,1001},hz);
        independent({50,1},hz);
    }
    for(unsigned hz:{30,60,120,144,240}){
        run({50,1},hz);
        run({60000,1001},hz);
        run({72,1},hz);
    }
    Scheduler sim;
    auto fail=[](Time){assert(false);};
    assert(!sim.arm(0,0,100,{0,1}));
    assert(!sim.arm(0,0,100,{300,1}));
    assert(!sim.arm(never-2,0,100,{25,1}));
    assert(!sim.arm(0,0,never,{1,2}));
    sim.restore(42,7);
    assert(!sim.dispatch(41,never,0,fail));
    assert(!sim.dispatch(45,41,8,fail));
    assert(!sim.dispatch(45,42,6,fail));
    Scheduler loaded;
    loaded.restore(sim.deadline(),sim.order());
    assert(loaded.dispatch(45,42,8,[&](Time due){
        assert(due==42 && !loaded.dispatch(45,never,0,fail));
        assert(loaded.arm(45,1,1000,{50,1}));
    }));
    assert(loaded.deadline()==65);
    assert(!loaded.dispatch(45,never,0,fail));
    assert(loaded.dispatch(10000,never,0,[&](Time){
        assert(loaded.arm(10000,2,1000,{100,1}));
    }));
    assert(loaded.deadline()==10010);
    Pacer clock;
    assert(clock.next(1,1000000,{50,1})==1);
    assert(clock.next(1,1000000,{50,1},.5)==20201);
    assert(clock.next(500000,1000000,{50,1})==500000);
}
