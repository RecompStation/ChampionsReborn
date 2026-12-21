#pragma once
#include "timing.hpp"
#include "ranges.hpp"
#include <cmath>
#include <span>
#include <bit>
#include <algorithm>
#include <vector>

namespace engine::presentation {
using timing::Time;
inline constexpr Time second=1000000000;

// Absolute display grid, independent of the arrival time of each new pair.
// The renderer can poll on snapshot arrival and while the producer is idle.
// Missed display slots are skipped. A stopped producer settles at the newest
// snapshot and then stops generating work.
struct Clock {
    Time start{},due{},origin{},period{},index{};
    unsigned rate{},rendered{};
    float fraction=1;
    void reset(){
        due=period=index=0;
        rate=0;
        fraction=1;
    }
    bool begin(Time now,unsigned hz,timing::Rate simulation){
        const auto step=simulation.duration(0,second);
        if(!hz || hz>second || step<=second/hz){reset();return false;}
        if(rate!=hz || step!=period || now<start || now-start>2*step || !due){
            origin=now;index=0;due=now;rate=hz;period=step;
        }
        start=now;fraction=0;
        return true;
    }
    bool advance(Time now){
        if(!rate || now<due || now<start)return false;
        fraction=std::min(1.f,float(now-start)/float(period));
        ++rendered;
        if(fraction>=1){rate=0;due=0;return true;}
        // Rebase at whole seconds to bound arithmetic over long runs.
        origin+=(now-origin)/second*second;
        index=((now-origin+1)*rate+second-1)/second;
        due=origin+(index*second)/rate;
        return true;
    }
};

struct Stamp {
    Time scene{},tick{},epoch{};
    bool follows(Stamp prior)const{
        return scene==prior.scene && epoch==prior.epoch && tick==prior.tick+1;
    }
};
struct Range {Time key;unsigned first,count;};

// Both rigid camera transforms and evaluated poses have been projected to
// homogeneous coordinates by the snapshot producer. Keep only the matching
// previous positions. Current materials, lighting, draw order and UI win.
template<class Vertex> class History {
    struct Point {float x,y,z,w;};
    struct Match {unsigned first,count;};
    std::vector<Point> positions;
    std::vector<Vertex> sampled;
    std::vector<Match> matches;
    // Frame-local indices, never pointers into the previous snapshot.
    struct Entry {Time key{};std::size_t index{};unsigned count{};};
    std::vector<Entry> slots;
    bool copied{},ordered{};
public:
    void clear(){matches.clear();copied=false;}
    bool pair(Stamp before,Stamp after,std::span<const Vertex> old,std::span<const Range> from,
              std::span<const Vertex> current,std::span<const Range> to){
        clear();
        if(!after.follows(before) || from.empty() || to.empty())return false;
        if(from.size()>1048576)return false;
        slots.assign(std::bit_ceil(from.size()*2),Entry{});
        const auto shift=64-std::countr_zero(slots.size());
        auto find=[&](Time key)->Entry&{
            auto i=((key^(key>>32))*0x9e3779b97f4a7c15ull)>>shift;
            while(slots[i].index && slots[i].key!=key)i=(i+1)&(slots.size()-1);
            return slots[i];
        };
        for(std::size_t i=0;i<from.size();++i){
            auto& e=find(from[i].key);
            if(e.index)e.index=from.size()+1;
            else e={from[i].key,i+1,0};
        }
        for(auto& r:to){auto& e=find(r.key);if(e.index)++e.count;}
        positions.resize(current.size());
        ordered=true;
        for(auto& r:to){
            auto& entry=find(r.key);
            if(!entry.index || entry.index>from.size() || entry.count!=1 || !r.count)continue;
            auto& src=from[entry.index-1];
            if(src.count!=r.count || src.first>old.size() || r.count>old.size()-src.first ||
               r.first>current.size() || r.count>current.size()-r.first)continue;
            bool valid=true;
            for(unsigned j=0;j<r.count;j++){
                auto& a=old[src.first+j];
                auto& b=current[r.first+j];
                auto finite=[](const auto& p){
                    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
                           std::isfinite(p.w) && p.w>0;
                };
                if(a.u!=b.u || a.v!=b.v || !finite(a) || !finite(b) ||
                   std::abs(a.x/a.w-b.x/b.w)>.35f || std::abs(a.y/a.w-b.y/b.w)>.35f ||
                   a.w>2*b.w || b.w>2*a.w){valid=false;break;}
                positions[r.first+j]={a.x,a.y,a.z,a.w};
            }
            if(valid){
                if(!matches.empty() && r.first<matches.back().first+matches.back().count)ordered=false;
                matches.push_back({r.first,r.count});
            }
        }
        return !matches.empty();
    }
    const std::vector<Vertex>& sample(const std::vector<Vertex>& current,float fraction,bool immutable=false){
        if(fraction>=1 || matches.empty() || current.size()<positions.size())return current;
        if(!immutable || !copied || sampled.size()!=current.size())sampled=current;
        copied=immutable;
        // Only disjoint spans may update sampled positions concurrently.
        auto interpolate=[&](std::size_t j) noexcept {
            auto r=matches[j];
            for(unsigned i=r.first;i<r.first+r.count;i++){
                auto& a=positions[i];
                auto& b=sampled[i];
                const auto& c=current[i];
                b.x=std::lerp(a.x,c.x,fraction);b.y=std::lerp(a.y,c.y,fraction);
                b.z=std::lerp(a.z,c.z,fraction);b.w=std::lerp(a.w,c.w,fraction);
            }
        };
        if(ordered && matches.size()>=64 && current.size()>=32768)
            sharedRanges().run(matches.size(),interpolate,8);
        else for(std::size_t j=0;j<matches.size();++j)interpolate(j);
        return sampled;
    }
};
}
