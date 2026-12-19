#pragma once
#include "timing.hpp"
#include <cmath>
#include <span>
#include <unordered_map>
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
    struct Entry {const Range* prior{};unsigned count{};};
public:
    void clear(){matches.clear();}
    bool pair(Stamp before,Stamp after,std::span<const Vertex> old,std::span<const Range> from,
              std::span<const Vertex> current,std::span<const Range> to){
        clear();
        if(!after.follows(before) || from.empty() || to.empty())return false;
        std::unordered_map<Time,Entry> entries;
        entries.reserve(from.size());
        for(auto& r:from){
            auto [it,fresh]=entries.try_emplace(r.key,Entry{&r});
            if(!fresh)it->second.prior=nullptr;
        }
        for(auto& r:to)if(auto it=entries.find(r.key);it!=entries.end())++it->second.count;
        positions.resize(current.size());
        for(auto& r:to){
            auto it=entries.find(r.key);
            if(it==entries.end() || !it->second.prior || it->second.count!=1 || !r.count)continue;
            auto& src=*it->second.prior;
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
            if(valid)matches.push_back({r.first,r.count});
        }
        return !matches.empty();
    }
    const std::vector<Vertex>& sample(const std::vector<Vertex>& current,float fraction){
        if(fraction>=1 || matches.empty() || current.size()<positions.size())return current;
        sampled=current;
        for(auto r:matches)for(unsigned i=r.first;i<r.first+r.count;i++){
            auto& a=positions[i];
            auto& b=sampled[i];
            b.x=std::lerp(a.x,b.x,fraction);b.y=std::lerp(a.y,b.y,fraction);
            b.z=std::lerp(a.z,b.z,fraction);b.w=std::lerp(a.w,b.w,fraction);
        }
        return sampled;
    }
};
}
