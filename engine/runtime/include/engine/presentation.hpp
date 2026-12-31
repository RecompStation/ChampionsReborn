#pragma once
#include "timing.hpp"
#include "ranges.hpp"
#include <cmath>
#include <span>
#include <bit>
#include <algorithm>
#include <type_traits>
#include <vector>
#if defined(__SSE2__)
#include <emmintrin.h>
#endif

namespace engine::presentation {
using timing::Time;
inline constexpr Time second=1000000000;

// Absolute display grid, independent of the arrival time of each new pair.
// The renderer can poll on snapshot arrival and while the producer is idle.
// Missed display slots are skipped. A stopped producer settles at the newest
// snapshot and then stops generating work.
struct Clock {
    static constexpr unsigned uncapped=~0u;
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
        if(!step || !hz || (hz!=uncapped && (hz>second || step<=second/hz))){reset();return false;}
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
        // Uncapped accepts each fresh timestamp, without a fixed display grid.
        if(rate==uncapped){due=now+1;return true;}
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
    // The source range already holds the full key. Keep only its one-based
    // index in the probe table. The high bit disqualifies ambiguous keys.
    static constexpr unsigned duplicate=1u<<31;
    std::vector<unsigned> slots,source,target;
    bool copied{},ordered{};
public:
    void clear(){matches.clear();copied=false;}
    bool pair(Stamp before,Stamp after,std::span<const Vertex> old,std::span<const Range> from,
              std::span<const Vertex> current,std::span<const Range> to){
        clear();
        if(!after.follows(before) || from.empty() || to.empty())return false;
        if(from.size()>1048576 || to.size()>=duplicate)return false;
        slots.assign(std::bit_ceil(from.size()*2),0);
        const auto shift=64-std::countr_zero(slots.size());
        auto find=[&](Time key)->unsigned&{
            auto i=((key^(key>>32))*0x9e3779b97f4a7c15ull)>>shift;
            while(slots[i] && from[(slots[i]&~duplicate)-1].key!=key)i=(i+1)&(slots.size()-1);
            return slots[i];
        };
        for(unsigned i=0;i<from.size();++i){
            auto& e=find(from[i].key);
            e=e ? e|duplicate : i+1;
        }
        // Resolve both directions before validating any vertices. A second
        // destination invalidates the first, including for clipped triangles.
        source.assign(to.size(),0);
        target.assign(from.size(),0);
        for(unsigned i=0;i<to.size();++i){
            auto& e=find(to[i].key);
            if(!e || (e&duplicate))continue;
            auto& prior=target[e-1];
            if(prior){
                source[prior-1]=0;
                e|=duplicate;
            }else{
                prior=i+1;
                source[i]=e;
            }
        }
        positions.resize(current.size());
        ordered=true;
        for(unsigned i=0;i<to.size();++i){
            auto& r=to[i];
            if(!source[i] || !r.count)continue;
            auto& src=from[source[i]-1];
            if(src.count!=r.count || src.first>old.size() || r.count>old.size()-src.first ||
               r.first>current.size() || r.count>current.size()-r.first)continue;
            bool valid=true;
            for(unsigned j=0;j<r.count;j++){
                auto& a=old[src.first+j];
                auto& b=current[r.first+j];
#if defined(__SSE2__)
                // Evaluate both projected points with one exact packed divide.
                auto av=_mm_setr_ps(a.x,a.y,a.z,a.w),bv=_mm_setr_ps(b.x,b.y,b.z,b.w);
                auto absMask=_mm_castsi128_ps(_mm_set1_epi32(0x7fffffff));
                auto aa=_mm_and_ps(av,absMask),bb=_mm_and_ps(bv,absMask);
                auto inf=_mm_set1_ps(INFINITY);
                if(a.u!=b.u || a.v!=b.v || !(a.w>0 && b.w>0) ||
                   _mm_movemask_ps(_mm_and_ps(_mm_cmplt_ps(aa,inf),_mm_cmplt_ps(bb,inf)))!=15 ||
                   a.w>2*b.w || b.w>2*a.w){valid=false;break;}
                auto xy=_mm_div_ps(_mm_movelh_ps(av,bv),_mm_setr_ps(a.w,a.w,b.w,b.w));
                auto delta=_mm_and_ps(_mm_sub_ps(xy,_mm_movehl_ps(xy,xy)),absMask);
                if(_mm_movemask_ps(_mm_cmpgt_ps(delta,_mm_set1_ps(.35f)))&3){valid=false;break;}
#else
                auto finite=[](const auto& p){
                    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
                           std::isfinite(p.w) && p.w>0;
                };
                if(a.u!=b.u || a.v!=b.v || !finite(a) || !finite(b) ||
                   std::abs(a.x/a.w-b.x/b.w)>.35f || std::abs(a.y/a.w-b.y/b.w)>.35f ||
                   a.w>2*b.w || b.w>2*a.w){valid=false;break;}
#endif
                positions[r.first+j]={a.x,a.y,a.z,a.w};
            }
            if(valid){
                if(!matches.empty() && r.first<matches.back().first+matches.back().count)ordered=false;
                // Coalesce only after each individual range passed all checks.
                // Limit each job so a long terrain strip can use every worker.
                if(!matches.empty() && matches.back().count<256 &&
                   r.first==matches.back().first+matches.back().count){
                    matches.back().count+=r.count;
                    continue;
                }
                matches.push_back({r.first,r.count});
            }
        }
        return !matches.empty();
    }
    const std::vector<Vertex>& sample(const std::vector<Vertex>& current,float fraction,bool immutable=false){
        if(fraction>=1 || matches.empty() || current.size()<positions.size())return current;
        const bool refresh=!immutable || !copied || sampled.size()!=current.size();
        copied=immutable;
        auto interpolate=[&](std::size_t first,std::size_t end) noexcept {
            for(auto i=first;i<end;i++){
                auto& a=positions[i];
                auto& b=sampled[i];
                const auto& c=current[i];
#if defined(__SSE2__)
                // Match std::lerp for finite endpoints, including its alternate
                // expression across zero and its endpoint rounding clamp.
                auto x=_mm_setr_ps(a.x,a.y,a.z,a.w),y=_mm_setr_ps(c.x,c.y,c.z,c.w);
                auto t=_mm_set1_ps(fraction),zero=_mm_setzero_ps();
                auto cross=_mm_or_ps(_mm_and_ps(_mm_cmple_ps(x,zero),_mm_cmpge_ps(y,zero)),
                                     _mm_and_ps(_mm_cmpge_ps(x,zero),_mm_cmple_ps(y,zero)));
                auto select=[](__m128 mask,__m128 yes,__m128 no){
                    return _mm_or_ps(_mm_and_ps(mask,yes),_mm_andnot_ps(mask,no));
                };
                auto mixed=_mm_add_ps(_mm_mul_ps(t,y),_mm_mul_ps(_mm_set1_ps(1-fraction),x));
                auto delta=_mm_sub_ps(y,_mm_andnot_ps(cross,x));
                auto linear=_mm_add_ps(_mm_andnot_ps(cross,x),_mm_mul_ps(t,delta));
                auto bounded=select(_mm_cmpgt_ps(y,x),_mm_min_ps(linear,y),_mm_max_ps(linear,y));
                auto p=std::bit_cast<Point>(select(cross,mixed,bounded));
                b.x=p.x;b.y=p.y;b.z=p.z;b.w=p.w;
#else
                b.x=std::lerp(a.x,c.x,fraction);b.y=std::lerp(a.y,c.y,fraction);
                b.z=std::lerp(a.z,c.z,fraction);b.w=std::lerp(a.w,c.w,fraction);
#endif
            }
        };
        // A single actor can span more vertices than hundreds of terrain
        // ranges. Divide by vertex count, including gaps and the UI tail.
        // The same worker copies and samples each block while it is hot.
        if constexpr(std::is_trivially_copyable_v<Vertex> && std::is_trivially_default_constructible_v<Vertex>){
            if(ordered && current.size()>=32768){
                if(refresh)sampled.resize(current.size());
                constexpr std::size_t block=2048;
                const auto size=refresh?current.size():positions.size();
                sharedRanges().run((size+block-1)/block,[&](std::size_t j) noexcept {
                    auto first=j*block,end=std::min(first+block,size);
                    if(refresh)std::copy_n(current.data()+first,end-first,sampled.data()+first);
                    auto it=std::partition_point(matches.begin(),matches.end(),
                        [first](Match m){return std::size_t(m.first)+m.count<=first;});
                    for(;it!=matches.end() && it->first<end;++it)
                        interpolate(std::max<std::size_t>(first,it->first),
                                    std::min(end,std::size_t(it->first)+it->count));
                },1);
                return sampled;
            }
        }
        if(refresh)sampled=current;
        for(auto m:matches)interpolate(m.first,std::size_t(m.first)+m.count);
        return sampled;
    }
};
}
