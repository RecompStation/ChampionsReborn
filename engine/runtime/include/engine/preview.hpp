#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

namespace engine::render {
// Inputs live with the preview, including attached meshes. No world lights,
// simulation events or mutable gameplay animation state are required.
struct PreviewLight {
    using RGB=std::array<float,3>;
    RGB ambient{},key{},direction{};
    bool enabled{};
    RGB shade(float x,float y,float z)const{
        float n=std::max(0.f,x*direction[0]+y*direction[1]+z*direction[2]);
        return {ambient[0]+key[0]*n,ambient[1]+key[1]*n,ambient[2]+key[2]*n};
    }
};
struct PreviewClock {
    std::uint64_t start{},last{};
    unsigned subject=~0u;
    float sample(unsigned id,std::uint64_t tick,float rate,unsigned frames){
        if(subject!=id || tick<last || tick-last>1)start=tick;
        subject=id;last=tick;
        return frames?float(std::fmod(double(tick-start)*rate,frames)):0.f;
    }
};
template<class Bone> struct Preview {
    float camera[16]{};
    PreviewLight light;
    std::span<Bone> palette;
    template<class Clip> bool sample(const Clip& clip,float time){
        return std::isfinite(time) && clip.evaluate(time,palette);
    }
};
}
