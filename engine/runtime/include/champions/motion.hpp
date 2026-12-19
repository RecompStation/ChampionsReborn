#pragma once
#include "frame.hpp"
#include "platform.hpp"
namespace champions::display {
// Retain positions only. Texture data, UI, lights and draw ordering always
// belong to the new scene. Objects which disappear are never resubmitted.
struct MotionHistory {
    struct Match {unsigned first,count;};
    std::vector<Vtx> positions,sampled;
    std::vector<Match> matches;
    std::uint64_t start{},due{},interval{},period{};
    unsigned rendered{},credit{},rate{},samples{},nextSample{};
    bool wasPal{};
    float fraction=1;
    void prepare(const Frame& old,const Frame& frame,std::uint64_t now,unsigned hz,bool pal){
        matches.clear();fraction=1;start=now;due=0;
        if(!hz || !frame.direct || !old.direct || !frame.world || !old.world ||
           old.w!=frame.w || old.h!=frame.h || frame.zone!=old.zone ||
           old.failed || frame.failed || old.motion.empty() || frame.motion.empty())return;
        interval=1000000000ull/std::clamp(hz,60u,240u);
        auto cadence=platform::TickRate::video(pal);
        period=cadence.duration(0,1000000000ull);
        if(interval>=period)return;
        std::unordered_map<std::uint64_t,const Frame::Range*> byKey;
        byKey.reserve(old.motion.size());
        for(auto& r:old.motion){
            auto [it,inserted]=byKey.emplace(r.key,&r);
            if(!inserted)it->second=nullptr;
        }
        positions.resize(frame.interfaceStart);
        for(auto& r:frame.motion){
            auto it=byKey.find(r.key);
            if(it==byKey.end() || !it->second)continue;
            auto& src=*it->second;
            if(src.count!=r.count || src.first+src.count>old.vertices.size() ||
               r.first+r.count>positions.size() || r.first+r.count>frame.vertices.size())continue;
            bool valid=true;
            for(unsigned j=0;j<r.count;j++){
                auto& a=old.vertices[src.first+j];
                auto& b=frame.vertices[r.first+j];
                // Reject cuts, near-plane changes and reused geometry.
                if(a.u!=b.u || a.v!=b.v || !(a.w>0 && b.w>0) ||
                   std::abs(a.x/a.w-b.x/b.w)>.35f || std::abs(a.y/a.w-b.y/b.w)>.35f ||
                   a.w>2*b.w || b.w>2*a.w){valid=false;break;}
            }
            if(!valid)continue;
            std::copy_n(old.vertices.begin()+src.first,r.count,positions.begin()+r.first);
            matches.push_back({r.first,r.count});
        }
        if(!matches.empty()){
            // Each simulation update already presents one picture. Carry
            // fractional extras between updates (120/50 = 2,2,3,2,3).
            // Reset on cadence changes and never burst after a stall.
            if(rate!=hz || wasPal!=pal){credit=0;rate=hz;wasPal=pal;}
            unsigned base=cadence.numerator;
            credit+=std::clamp(hz,60u,240u)*cadence.denominator;
            samples=credit/base;
            credit%=base;
            interval=period/samples;
            nextSample=1;
            due=now+(samples>1?interval:period*2);
            fraction=0;
        }
    }
    bool advance(std::uint64_t now){
        if(!due || now<due)return false;
        fraction=std::min(1.f,float(now-start)/period);
        nextSample=unsigned((std::min(now-start,period)/interval)+1);
        due=fraction>=1?0:start+(nextSample<samples?nextSample*interval:period*2);
        ++rendered;
        return true;
    }
    const std::vector<Vtx>& sample(const Frame& frame){
        if(fraction>=1 || matches.empty())return frame.vertices;
        sampled=frame.vertices;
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
