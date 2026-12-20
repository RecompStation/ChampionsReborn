#pragma once
#include "animation.hpp"
#include "engine/streams.hpp"

namespace champions::display {
using engine::render::gpu::BufferMirror;
using engine::render::gpu::PageMirror;
using engine::render::gpu::Vtx;
using engine::render::gpu::vertexLimit;
using engine::render::gpu::wordLimit;
using StreamTypes=engine::render::gpu::Streams<Vec>;
using Influence=StreamTypes::Influence;
using Rig=StreamTypes::Rig;
using Geometry=StreamTypes::Geometry;
using Instance=StreamTypes::Instance;
using SceneQueue=StreamTypes::SceneQueue;
struct Residency : StreamTypes::Residency {
    void plan(const SceneQueue& queue,unsigned stop,unsigned w,unsigned h,bool sampled=false,std::span<const Vtx> vertices={},unsigned quality=0){
        StreamTypes::Residency::plan(queue,w && h?stop:0,[=](const float* m){
            return animation::Four{m[0]/w,-m[1]/h,std::ldexp(m[2],-46)/65535.f,m[3]};
        },sampled,vertices,quality);
    }
};
}
