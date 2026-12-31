#include "engine/presentation.hpp"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>

using namespace engine::presentation;
struct Vertex {float x,y,z,w,u,v;unsigned color,texture;};
static_assert(sizeof(Vertex)==32);

int main(int argc,char**){
    History<Vertex> history;
    std::mt19937 rng(23);
    std::uniform_real_distribution<float> pos(-2,2);
    constexpr unsigned n=54000;
    std::vector<Vertex> old,current;
    std::vector<Range> from,to;
    for(unsigned i=0;i<n;i++){
        auto key=i%17 ? Time(i)*3 : (Time(1)<<63)+i;
        from.push_back({key,3*i,3});
        for(unsigned j=0;j<3;j++){
            Vertex a{pos(rng),pos(rng),pos(rng),4,pos(rng),pos(rng),i,j};
            if(i%29==0)a.x=-0.f;
            Vertex b=a;
            b.x+=pos(rng)*.25f;b.y+=pos(rng)*.25f;b.z+=pos(rng);b.w+=pos(rng)*.1f;
            if(i%29==0)b.x=0.f;
            b.color=~i;
            old.push_back(a);current.push_back(b);
        }
    }
    to=from;
    auto pair=[&]{return history.pair({1,2,3},{1,3,3},old,from,current,to);};
    if(argc>1){
        if(argc>2)from=to={{123,0,unsigned(old.size())}};
        using C=std::chrono::steady_clock;
        std::vector<double> samples;
        for(unsigned i=0;i<330;i++){
            auto start=C::now();
            if(!pair())return 1;
            for(float t:{.125f,.625f}){
                auto& result=history.sample(current,t,true);
                if(result[i].color!=current[i].color)return 2;
            }
            if(i>=30)samples.push_back(std::chrono::duration<double,std::micro>(C::now()-start).count());
        }
        std::sort(samples.begin(),samples.end());
        std::printf("Pair + two samples, median %.1f us, p99 %.1f us\n",samples[150],samples[296]);
        return 0;
    }
    from.push_back(from[0]);to.push_back(to[1]);to.push_back(to[1]);
    current[8].u+=1;
    current[11].w=0;
    current[14].z=INFINITY;
    current[17].x=NAN;
    current[20].y=100;
    to[7].first=unsigned(current.size());
    old[24].x=0;current[24].w=old[24].w=1;
    old[24].y=current[24].y=0;current[24].x=.35f;
    // Crossing zero must not evaluate an overflowing difference. Keep
    // signed zero, even where the interpolation has identical endpoints.
    old[25].z=-std::numeric_limits<float>::max();
    current[25].z=std::numeric_limits<float>::max();
    old[26].z=current[26].z=-0.f;
    for(unsigned pass=0;pass<2;pass++){
        assert(pair());
        for(float t:{0.f,.001f,.25f,.75f,.99999994f,1.f}){
            auto expected=current;
            if(t<1)for(unsigned i=24;i<expected.size();i++){
                auto& a=old[i];auto& b=expected[i];
                b.x=std::lerp(a.x,b.x,t);b.y=std::lerp(a.y,b.y,t);
                b.z=std::lerp(a.z,b.z,t);b.w=std::lerp(a.w,b.w,t);
            }
            const auto& result=history.sample(current,t,true);
            assert(result.size()==expected.size());
            assert(!std::memcmp(result.data(),expected.data(),result.size()*sizeof(Vertex)));
        }
        std::reverse(to.begin(),to.end());
    }
    // Shuffle the source records independently of the vertex stream.
    // Duplicate IDs, mismatched lengths and absent keys stay at the endpoint.
    std::shuffle(from.begin(),from.end(),rng);
    to[10].count=2;
    to[11].key=~Time(0);
    assert(pair());
    const auto& remapped=history.sample(current,.4f,true);
    for(unsigned i=24;i<current.size();++i){
        auto expected=current[i];
        if(i<30 || i>=36){
            expected.x=std::lerp(old[i].x,expected.x,.4f);
            expected.y=std::lerp(old[i].y,expected.y,.4f);
            expected.z=std::lerp(old[i].z,expected.z,.4f);
            expected.w=std::lerp(old[i].w,expected.w,.4f);
        }
        assert(!std::memcmp(&expected,&remapped[i],sizeof(Vertex)));
    }
    // Exercise spans straddling blocks, a large gap and a non-world tail.
    // Refresh attributes on every new pair, even at the same vector size.
    for(unsigned size:{32768u,37019u,37019u,33000u}){
        old.resize(size);current.resize(size+2531);
        for(unsigned i=0;i<current.size();++i){
            current[i]={.25f,.125f,2.f,1.f,0,0,unsigned(rng()),i};
            if(i<size)old[i]={0,0,1,1,0,0,0,0};
        }
        from=to={{1,2047,2},{2,4095,16385},{3,size-10,10}};
        assert(pair());
        for(float t:{.125f,.5f,.875f}){
            auto expected=current;
            for(auto m:to)for(unsigned i=m.first;i<m.first+m.count;++i){
                expected[i].x=t*.25f;expected[i].y=t*.125f;expected[i].z=1+t;
            }
            auto& v=history.sample(current,t,true);
            assert(v.size()==expected.size());
            assert(!std::memcmp(v.data(),expected.data(),v.size()*sizeof(Vertex)));
        }
        current.back().color^=1;
        assert(history.sample(current,.5f).back().color==current.back().color);
    }
    std::puts("Presentation history passed");
}
