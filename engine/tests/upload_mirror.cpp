// Compare the ordered GPU upload ranges and host mirror under fragmentation,
// including cold allocation, non-page tails, shrink, clear and regrowth.
#include "engine/streams.hpp"
#include <cassert>
#include <cstdio>
#include <random>

using namespace engine::render::gpu;
template<class T> void exercise(){
    BufferMirror<T> mirror;
    constexpr auto page=BufferMirror<T>::page;
    std::vector<T> source,device;
    std::mt19937 random(21);
    auto caller=std::this_thread::get_id();
    auto submit=[&](unsigned expectedWrites=~0u){
        unsigned transfers=0,writes=0;
        std::size_t previous=0,sent=0;
        device.resize(source.size());
        auto reused=mirror.sync(source,[&](std::size_t first,std::size_t count){
            assert(transfers==1 && caller==std::this_thread::get_id());
            assert(count && first>=previous && first+count<=source.size());
            assert(first*sizeof(T)%4==0 && count*sizeof(T)%4==0);
            previous=first+count;
            std::memcpy(device.data()+first,source.data()+first,count*sizeof(T));
            sent+=count;
            ++writes;
        },[&]{
            assert(!transfers && !writes && caller==std::this_thread::get_id());
            ++transfers;
        });
        assert(transfers==1 && writes<=mirror.maxWrites && reused+sent==source.size());
        assert(expectedWrites==~0u || writes==expectedWrites);
        assert(mirror.prior.size()==source.size());
        if(!source.empty()){
            assert(!std::memcmp(mirror.prior.data(),source.data(),source.size()*sizeof(T)));
            assert(!std::memcmp(device.data(),source.data(),source.size()*sizeof(T)));
        }
        return sent*sizeof(T);
    };
    // One change on each side of a page boundary, plus a distant change.
    // The two-page run should remain one write, trimmed at both ends.
    for(auto pages:{8u,320u}){
        source.resize(pages*page+3);
        assert(submit()==source.size()*sizeof(T));
        auto flip=[&](std::size_t i){
            reinterpret_cast<unsigned char*>(&source[i])[sizeof(T)-1]^=128;
        };
        flip(2*page-1);flip(2*page);flip(5*page+page/2);
        auto sparse=submit(2);
        assert(sparse==3*sizeof(T));
        std::printf("%u pages, %zu byte elements: sparse write %zu -> %zu bytes\n",
            pages,sizeof(T),3*page*sizeof(T),sparse);
        assert(!submit());
        auto oldSize=source.size();
        source.resize(oldSize+7);
        assert(submit()==7*sizeof(T));
        source.resize(oldSize);
        assert(!submit());
        // A replaced device buffer has no known prefix, even for all zeros.
        mirror.prior.clear();
        for(auto& value:source)value={};
        assert(submit()==source.size()*sizeof(T));
        mirror.prior.clear();
    }
    for(unsigned pages:{0,100,320,321,128,256,7,0,512}){
        source.resize(pages ? pages*page+3 : 0);
        submit();
        for(int round=0;round<5;round++){
            for(std::size_t i=0;i<source.size();i+=2*page){
                auto& v=source[i];
                reinterpret_cast<unsigned char*>(&v)[random()%sizeof(T)]^=1;
            }
            submit();
            submit();
        }
        mirror.prior.clear();
        submit();
    }
}
int main(){
    exercise<unsigned>();
    exercise<Vtx>();
}
