#pragma once
#include "ps2/os.hpp"
#include <atomic>
#include <charconv>
#include <cstdio>

namespace ps2::visual {
// Stable launcher protocol across editions. Never serialize device state
// into guest checkpoints or overwrite the preference after a fallback.
enum Api : unsigned { automatic, vulkan, d3d12, other };
#ifdef _WIN32
inline constexpr unsigned apiCount=3;
#else
inline constexpr unsigned apiCount=2;
#endif
inline constexpr const char* apiName(unsigned value){
    return value==automatic?"Automatic":value==vulkan?"Vulkan":value==d3d12?"Direct3D 12":"Other";
}
inline const unsigned startupApi=[]()->unsigned{
    const auto s=os::env("RTA_GRAPHICS_API");
    if(s=="1")return vulkan;
    if(s=="2" && apiCount>2)return d3d12;
    return automatic;
}();
inline std::atomic<unsigned> requestedApi{startupApi},activeApi{automatic};
inline std::atomic<bool> fallbackNotice{false};
inline void setApi(unsigned value){
    if(value>=apiCount)return;
    requestedApi.store(value);
    std::fprintf(stderr,"[rta-api] %u\n",value);
    std::fflush(stderr);
}
inline std::string apiLabel(){
    const unsigned pref=requestedApi.load(),active=activeApi.load();
    std::string label="Graphics API: ";
    label+=apiName(pref);
    if(pref!=startupApi)label+=" - Restart";
    else if(active && active!=pref)label+=" ("+std::string(apiName(active))+")";
    return label;
}
enum Feature : unsigned {
    meshes=1, lighting=2, shadows=4, grade=8, smooth=16, textures=32,
    occlusion=64, bloom=128, haze=256, post=occlusion|bloom|haze, renderer=512, animation=1024,
    dynamic=2048, castShadows=4096, reflections=8192, mist=16384, economy=32768, nativeMode=65536,
    anisotropic=131072, gpuShadows=262144,
    displayUI=1u<<19, enhancedText=1u<<20, filterMask=3u<<21, zoomMask=7u<<23,
    detail=1u<<26, surfaces=1u<<27, scalable=1u<<28, uiPack=1u<<29, water=1u<<30,
    nativeExtras=water|scalable|uiPack|displayUI|enhancedText|filterMask|zoomMask|detail|surfaces,
    enhanced=water|dynamic|castShadows|reflections|mist|detail|surfaces
};
inline constexpr unsigned uiQuality(unsigned bits){
    return (bits&filterMask)==filterMask?2u:unsigned(bool(bits&displayUI));
}
// Retain the old bit positions so existing profiles still parse. UI
// quality wins over conflicting legacy text choices on load and live edits.
inline constexpr unsigned normalize(unsigned bits){
    const auto level=uiQuality(bits);
    return (bits&~(mist|scalable|enhancedText)) |
           (level==2?unsigned(scalable):level?unsigned(enhancedText):0u);
}
static_assert(normalize(mist|scalable|enhancedText)==0);
static_assert(normalize(displayUI|scalable)==(displayUI|enhancedText));
static_assert(normalize(displayUI|filterMask|enhancedText|mist)==(displayUI|filterMask|scalable));
inline constexpr unsigned zoomLevels[]={100,110,125,150,75,90};
inline unsigned zoom(unsigned bits){return zoomLevels[((bits>>23)&7)%6];}
constexpr unsigned mask=nativeExtras|63|post|renderer|animation|enhanced|economy|nativeMode|anisotropic|gpuShadows;
inline constexpr unsigned defaults=smooth;
inline const bool managed=!os::env("RTA_VISUAL").empty();
inline unsigned initial(){
    const auto value=os::env("RTA_VISUAL");
    if(value.empty())return os::env("RTA_NATIVE_MESH")=="1" ? meshes|smooth : defaults;
    unsigned bits=0;
    const auto end=value.data()+value.size();
    auto parsed=std::from_chars(value.data(),end,bits);
    return parsed.ec==std::errc{} && parsed.ptr==end && bits<=mask ? normalize(bits) : 0;
}
// The scene hooks and GPU queues select their protocol once at startup.
// Keep the requested mode separate so live adjustments cannot split a frame.
inline const unsigned startup=initial();
// The legacy mask has no room for two more levels. Keep its grade bit
// as the persisted boost toggle for older launchers.
inline std::atomic<unsigned> toneSettings{[](){
    const auto value=os::env("RTA_TONE");
    unsigned n=0;
    auto end=value.data()+value.size();
    auto parsed=std::from_chars(value.data(),end,n);
    if(parsed.ec==std::errc{} && parsed.ptr==end && n<16)return n;
    return unsigned(bool(startup&grade));
}()};
inline unsigned tone(){return toneSettings.load(std::memory_order_relaxed);}
inline void setTone(unsigned levels){
    toneSettings.store(levels&15u,std::memory_order_relaxed);
    std::fprintf(stderr,"[rta-tone] %u\n",levels&15u);
    std::fflush(stderr);
}
inline const bool nativeStartup=(startup&nativeMode)!=0;
inline std::atomic<unsigned> settings{startup};
inline unsigned requested(){return settings.load(std::memory_order_relaxed);}
inline unsigned flags(){
    auto bits=requested()&~(nativeMode|grade);
    if(tone())bits|=grade; // Both adjustments use the same world mask.
    // Both legacy shadow flags represent the enhanced preset. Use the
    // active backend until a requested renderer change takes effect.
    if(bits&gpuShadows)bits|=castShadows;
    if(!nativeStartup)return bits&~(anisotropic|gpuShadows|nativeExtras);
    if(bits&castShadows)bits|=gpuShadows;
    return bits|renderer;
}
inline unsigned look(unsigned value){
    return (value&~1u)|unsigned((flags()&smooth)!=0);
}
inline void set(unsigned bits){
    bits=normalize(bits);
    settings.store(bits&mask,std::memory_order_relaxed);
    std::fprintf(stderr,"[rta-visual] %u\n",bits&mask);
    std::fflush(stderr);
}
} // namespace ps2::visual
