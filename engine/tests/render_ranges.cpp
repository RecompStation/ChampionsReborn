// Standalone C++20. Exercise delayed wakes, concurrent callers, throwing
// foreground work and immediate destruction of inputs after every join.
#include "engine/ranges.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <vector>

static void check(engine::Ranges& pool,unsigned seed){
    for(unsigned round=0;round<4000;++round){
        unsigned n=(round+seed)%4==0?0:(round+seed)%4==1?1:(17*round+seed)%2048;
        std::vector<std::atomic<unsigned>> visits(n);
        bool fail=round%37==0,caught=false,foreground=false;
        try{
            pool.overlap(n,[&](std::size_t i) noexcept {
                if(i>=n || visits[i].fetch_add(1,std::memory_order_relaxed))std::abort();
                if(i==0 && round%23==0)std::this_thread::yield();
            },[&]{
                if(foreground)std::abort();
                foreground=true;
                if(fail)throw 7;
            },round%64);
        }catch(int e){caught=e==7;}
        if(!foreground || fail!=caught)std::abort();
        for(auto& v:visits)if(v!=1)std::abort();
    }
}

int main(int argc,char** argv){
    engine::Ranges pool;
    std::thread other([&]{check(pool,53);});
    check(pool,0);
    other.join();
    check(pool,1);
    std::puts("Renderer worker join checks passed");
    if(argc!=2 || std::string_view(argv[1])!="--bench")return 0;
    using namespace std::chrono;
    for(unsigned n:{1,20,640}){
        std::vector<double> times(5000);
        std::vector<unsigned> data(n);
        for(double& value:times){
            auto start=steady_clock::now();
            pool.run(n,[&](std::size_t i) noexcept {++data[i];},n>100?16:1);
            value=duration<double,std::micro>(steady_clock::now()-start).count();
        }
        for(auto& x:data)if(x!=times.size())std::abort();
        std::sort(times.begin(),times.end());
        std::printf("%u tasks median %.2f us p99 %.2f us\n",n,times[2500],times[4949]);
    }
}
