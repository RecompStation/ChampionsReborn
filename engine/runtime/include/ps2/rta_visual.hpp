#pragma once
#include "ps2/os.hpp"
#include <atomic>
#include <charconv>
#include <cstdio>

namespace ps2::visual {
enum Feature : unsigned {
    meshes=1, lighting=2, shadows=4, grade=8, smooth=16, textures=32,
    occlusion=64, bloom=128, haze=256, post=occlusion|bloom|haze, renderer=512, animation=1024
};
constexpr unsigned mask=63|post|renderer|animation;
inline constexpr unsigned defaults=smooth;
inline const bool managed=!os::env("RTA_VISUAL").empty();
inline unsigned initial(){
    const auto value=os::env("RTA_VISUAL");
    if(value.empty())return os::env("RTA_NATIVE_MESH")=="1" ? meshes|smooth : defaults;
    unsigned bits=0;
    const auto end=value.data()+value.size();
    auto parsed=std::from_chars(value.data(),end,bits);
    return parsed.ec==std::errc{} && parsed.ptr==end && bits<=mask ? bits : 0;
}
inline std::atomic<unsigned> settings{initial()};
inline unsigned flags(){return settings.load(std::memory_order_relaxed);}
inline unsigned look(unsigned value){
    return (value&~1u)|unsigned((flags()&smooth)!=0);
}
inline void set(unsigned bits){
    settings.store(bits&mask,std::memory_order_relaxed);
    std::fprintf(stderr,"[rta-visual] %u\n",bits&mask);
    std::fflush(stderr);
}
} // namespace ps2::visual
