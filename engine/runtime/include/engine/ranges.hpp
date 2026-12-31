#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <system_error>

namespace engine {
// A synchronous fork/join for independent, nonthrowing operations. The
// caller participates. Concurrent submissions simply run inline.
class Ranges {
    std::array<std::thread,3> threads;
    std::mutex submit,mutex;
    std::condition_variable start,finish;
    unsigned workers{},active{},generation{};
    bool stop{};
    std::atomic<std::size_t> next{};
    std::size_t end{},chunk{};
    void (*invoke)(const void*,std::size_t){};
    const void* job{};
    void consume(){
        for(;;){
            auto first=next.fetch_add(chunk,std::memory_order_relaxed);
            if(first>=end)return;
            for(auto i=first;i<std::min(end,first+chunk);++i)invoke(job,i);
        }
    }
    void worker(){
        unsigned seen=0;
        std::unique_lock lock(mutex);
        for(;;){
            start.wait(lock,[&]{return stop || generation!=seen;});
            if(stop)return;
            seen=generation;
            // A wake may arrive after the caller finished all the work,
            // or even after another submission. Join only workers that
            // enter this job, under the same mutex that retires it.
            if(!job || next.load(std::memory_order_relaxed)>=end)continue;
            ++active;
            lock.unlock();
            consume();
            lock.lock();
            if(!--active)finish.notify_one();
        }
    }
public:
    Ranges(){
        auto cores=std::thread::hardware_concurrency();
        auto limit=cores>=8?3u:cores>=4?1u:0u;
        try{
            while(workers<limit){
                threads[workers]=std::thread([this]{worker();});
                ++workers;
            }
        }catch(const std::system_error&){ /* Use the available threads. */ }
    }
    ~Ranges(){
        {std::lock_guard guard(mutex);stop=true;}
        start.notify_all();
        for(unsigned i=0;i<workers;i++)threads[i].join();
    }
    template<class F> void run(std::size_t n,const F& fn,std::size_t grain=128){
        static_assert(noexcept(fn(std::size_t{})));
        // A single chunk cannot be shared. Avoid waking idle workers for it.
        if(n<=std::max<std::size_t>(1,grain)){
            for(std::size_t i=0;i<n;++i)fn(i);
            return;
        }
        overlap(n,fn,[]{},grain);
    }
    // The foreground task may throw. Always join before releasing its inputs.
    template<class F,class Main> void overlap(std::size_t n,const F& fn,Main main,std::size_t grain=128){
        static_assert(noexcept(fn(std::size_t{})));
        if(!n){main();return;}
        std::unique_lock guard(submit,std::try_to_lock);
        if(!guard || !workers){
            for(std::size_t i=0;i<n;i++)fn(i);
            main();
            return;
        }
        std::unique_lock lock(mutex);
        job=&fn;end=n;chunk=std::max<std::size_t>(1,grain);next.store(0,std::memory_order_relaxed);
        invoke=[](const void* p,std::size_t i){(*static_cast<const F*>(p))(i);};
        ++generation;
        lock.unlock();
        // Even a single chunk can run alongside the foreground task.
        if(n<=chunk)start.notify_one();
        else start.notify_all();
        auto join=[&]{
            consume();
            lock.lock();
            finish.wait(lock,[&]{return !active;});
            job=nullptr;
        };
        try{main();}catch(...){join();throw;}
        join();
    }
};
inline Ranges& sharedRanges(){
    static Ranges pool;
    return pool;
}
}
