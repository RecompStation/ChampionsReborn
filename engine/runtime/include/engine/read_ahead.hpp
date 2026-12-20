#pragma once
#include <array>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace engine::io {
// Single producer/consumer owner, one FIFO worker. No I/O under the lock.
// A slot stays charged until taken. Cancellation immediately drops the ring,
// leaving at most one obsolete read in flight. The reader must respect limit
// before allocating and return true only after validating a complete asset.
template<class Key,std::size_t Capacity> class ReadAhead {
    static_assert(Capacity>0);
public:
    using Bytes=std::vector<std::uint8_t>;
    using Reader=std::function<bool(Key,Bytes&,std::size_t)>;
    struct Result {Key key{};Bytes bytes;bool valid{};};
private:
    std::array<Result,Capacity> slots{};
    std::size_t head{},count{},complete{};
    std::uint64_t epoch{};
    bool closing{};
    std::mutex mutex;
    std::condition_variable wake;
    const std::size_t limit;
    Reader read;
    std::thread worker;
    void run(){
        std::unique_lock lock(mutex);
        for(;;){
            wake.wait(lock,[&]{return closing || complete<count;});
            if(closing)return;
            const auto generation=epoch;
            auto& slot=slots[(head+complete)%Capacity];
            auto key=slot.key;
            lock.unlock();
            Bytes data;
            bool valid=false;
            try{valid=read(key,data,limit) && data.size()<=limit;}
            catch(...){/* A failed optional read publishes no bytes. */}
            lock.lock();
            if(closing)return;
            if(epoch!=generation)continue;
            if(valid)slot.bytes=std::move(data);
            slot.valid=valid;
            ++complete;
        }
    }
public:
    explicit ReadAhead(std::size_t limit,Reader reader):
        limit(limit),read(std::move(reader)),worker([this]{run();}){}
    ~ReadAhead(){
        {std::lock_guard lock(mutex);closing=true;}
        wake.notify_one();
        worker.join();
    }
    bool request(Key key){
        std::lock_guard lock(mutex);
        for(std::size_t i=0;i<count;++i)
            if(slots[(head+i)%Capacity].key==key)return true;
        if(count==Capacity)return false;
        slots[(head+count)%Capacity].key=key;
        ++count;
        wake.notify_one();
        return true;
    }
    std::optional<Result> take(){
        std::lock_guard lock(mutex);
        if(!complete)return {};
        auto result=std::move(slots[head]);
        slots[head]={};
        head=(head+1)%Capacity;
        --complete;--count;
        return result;
    }
    void cancel(){
        std::lock_guard lock(mutex);
        ++epoch;
        for(auto& slot:slots)slot={};
        head=count=complete=0;
    }
};
}
