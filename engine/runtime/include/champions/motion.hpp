#pragma once
#include "frame.hpp"
#include "platform.hpp"

namespace champions::display {
struct MotionHistory : engine::presentation::Clock {
    engine::presentation::History<Vtx> geometry;
    void prepare(const Frame& old,const Frame& frame,std::uint64_t now,unsigned hz,bool pal){
        auto world=[](const Frame& f){
            return std::span<const Vtx>(f.vertices).first(std::min<std::size_t>(f.interfaceStart,f.vertices.size()));
        };
        if(!hz || !frame.direct || !old.direct || !frame.world || !old.world ||
           old.w!=frame.w || old.h!=frame.h || old.outputHeight!=frame.outputHeight ||
           old.failed || frame.failed || frame.dropped || old.dropped ||
           !geometry.pair({old.zone,old.tick,old.epoch},{frame.zone,frame.tick,frame.epoch},
                          world(old),old.motion,world(frame),frame.motion)){
            geometry.clear();
            reset();
            return;
        }
        begin(now,hz,platform::TickRate::video(pal));
    }
    const std::vector<Vtx>& sample(const Frame& frame){
        return geometry.sample(frame.vertices,fraction,true);
    }
};
}
