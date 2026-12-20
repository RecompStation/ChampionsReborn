// Asset-free deterministic test. Hold the worker inside a synthetic read
// until the simulation itself releases it. No sleep-based speed threshold.
#include "engine/read_ahead.hpp"
#include "engine/timing.hpp"
#include <atomic>
#include <chrono>
#include <future>
#include <stdexcept>
#include <cstdio>

static void check(bool value){
    if(!value)throw std::runtime_error("read-ahead contract");
}
int main(){
    using namespace std::chrono_literals;
    using Queue=engine::io::ReadAhead<unsigned,3>;
    using namespace engine::timing;
    std::promise<void> started,release;
    auto gate=release.get_future();
    std::atomic<unsigned> calls{};
    Queue reads(4,[&](unsigned key,Queue::Bytes& bytes,std::size_t limit){
        unsigned sequence=++calls;
        bytes.push_back(1);
        if(sequence==1){
            started.set_value();
            if(gate.wait_for(5s)!=std::future_status::ready)return false;
        }
        if(key==3)return false;
        if(key==4)throw std::runtime_error("injected failure");
        if(key==5){bytes.resize(limit+1);return true;}
        bytes.push_back(std::uint8_t(sequence));
        return true;
    });
    auto take=[&]{
        auto until=std::chrono::steady_clock::now()+5s;
        while(std::chrono::steady_clock::now()<until){
            if(auto result=reads.take())return std::move(*result);
            std::this_thread::yield();
        }
        throw std::runtime_error("worker timeout");
    };
    check(reads.request(1));
    check(started.get_future().wait_for(5s)==std::future_status::ready);
    check(reads.request(1) && reads.request(2) && reads.request(3) && !reads.request(4));
    Scheduler simulation;
    Time anchor=0;
    for(unsigned tick=0;tick<600;++tick){
        check(simulation.arm(anchor,tick,294912000,{60000,1001}));
        check(simulation.dispatch(simulation.deadline(),never,0,[&](Time due){
            anchor=due;
            check(!reads.take());
        }));
    }
    check(anchor==2952069120ull && calls==1);
    reads.cancel();
    check(reads.request(1) && reads.request(3) && reads.request(4));
    release.set_value();
    auto current=take();
    check(current.key==1 && current.valid && current.bytes==Queue::Bytes({1,2}));
    check(reads.request(5));
    for(unsigned key:{3,4,5}){
        auto result=take();
        check(key==result.key && !result.valid && result.bytes.empty());
    }
    check(calls==5 && !reads.take());
    check(reads.request(6) && reads.request(7));
    check(take().key==6);
    reads.cancel();
    check(reads.request(8));
    auto recovered=take();
    check(recovered.key==8 && recovered.valid && !reads.take());
    std::puts("600 simulation ticks advanced during a blocked read. FIFO, bounds, failures and cancellation passed.");
}
