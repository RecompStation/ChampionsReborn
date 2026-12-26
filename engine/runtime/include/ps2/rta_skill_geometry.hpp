#pragma once
#include <cmath>

// Shared between rollback simulation and the read-only scene renderer.
// These coordinates are in the native world's horizontal plane.
namespace ps2::skill_geometry {
constexpr unsigned waveBase=0x72000, waveCount=128, waveStride=64;
constexpr unsigned ruleBase=0x6a000, ruleStride=6144, shotTag=0x50524a31;
constexpr unsigned liveRecords(unsigned seat){return ruleBase+seat*ruleStride+3072;}
struct Direction {float x,y;};
constexpr float waveRadius(unsigned feet){return 12.f*feet;}
inline Direction lane(float dx,float dy,unsigned index,unsigned count,unsigned degrees){
    if(count<=1)return {dx,dy};
    float angle=(float(index)/(count-1)-.5f)*degrees*.01745329252f;
    float c=std::cos(angle),s=std::sin(angle);
    return {dx*c-dy*s,dy*c+dx*s};
}
inline bool cone(float x,float y,float dx,float dy,unsigned degrees){
    return x*dx+y*dy+.0001f>=std::sqrt(x*x+y*y)*std::cos(degrees*.00872664626f);
}
}
