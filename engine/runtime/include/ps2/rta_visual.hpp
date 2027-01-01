#pragma once
#include "ps2/os.hpp"
#include <atomic>
#include <charconv>
#include <cstdio>

namespace ps2::visual {
// Menu hints are string literals, shared with the window thread.
inline std::atomic<const char*> menuHint{nullptr};
inline std::atomic<unsigned long long> menuHintFrame{0};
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
inline constexpr unsigned defaults=smooth|nativeMode;
inline const bool managed=!os::env("RTA_VISUAL").empty();
inline unsigned initial(){
    const auto value=os::env("RTA_VISUAL");
    unsigned bits=defaults;
    if(!value.empty()){
        // Both launchers migrate old settings. Direct offline comparison tools
        // still pass an explicit raw mask for their reference renders.
        unsigned raw=0;
        const auto end=value.data()+value.size();
        auto parsed=std::from_chars(value.data(),end,raw);
        if(parsed.ec==std::errc{} && parsed.ptr==end && raw<=mask)bits=normalize(raw);
    }else if(!os::env("RTA_TERRAIN_PASS").empty() || !os::env("RTA_NATIVE_MESH").empty()){
        // Preserve the low-level scene handoff used by standalone tests.
        bits=os::env("RTA_NATIVE_MESH")=="1" ? meshes|smooth : smooth;
    }
    if(!os::env("RTA_CON_ASSETS").empty() || !os::env("RTA_ROOM_PIPE").empty() ||
       !os::env("RTA_NATIVE_PARTY").empty())return bits|nativeMode;
    return os::env("CHAMPIONS_DEV_ORIGINAL")=="1" ? bits&~nativeMode : bits;
}
// The scene hooks and GPU queues must keep the same protocol until exit.
inline const unsigned startup=initial();
// Bit 6 distinguishes two three-bit levels from legacy two-bit pairs on disk.
constexpr unsigned decodeTone(unsigned value,unsigned fallback){
    if(value<16)return (value&3u)|((value>>2)<<3);
    return value>=64 && value<=109 && (value&7u)<=5 ? value-64 : fallback;
}
static_assert(decodeTone(15,0)==27 && decodeTone(109,0)==45 && decodeTone(70,1)==1);
inline std::atomic<unsigned> toneSettings{[](){
    const auto value=os::env("RTA_TONE");
    unsigned n=0;
    auto end=value.data()+value.size();
    auto parsed=std::from_chars(value.data(),end,n);
    if(parsed.ec==std::errc{} && parsed.ptr==end)return decodeTone(n,unsigned(bool(startup&grade)));
    return unsigned(bool(startup&grade));
}()};
inline unsigned tone(){return toneSettings.load(std::memory_order_relaxed);}
inline void setTone(unsigned levels){
    if((levels&7u)>5 || (levels>>3)>5)return;
    toneSettings.store(levels,std::memory_order_relaxed);
    std::fprintf(stderr,"[rta-tone] %u\n",64u+levels);
    std::fflush(stderr);
}
inline const bool nativeStartup=(startup&nativeMode)!=0;
// Both legacy enhanced shadow flags migrate to Medium. The existing
// flags still own enablement and the Original renderer's binary mode.
inline std::atomic<unsigned> shadowQuality{[](){
    auto v=os::env("RTA_SHADOW_QUALITY");
    return v.size()==1 && v[0]>='1' && v[0]<='3'?unsigned(v[0]-'0'):2u;
}()};
inline void setShadowQuality(unsigned level){
    if(level<1 || level>3)return;
    shadowQuality.store(level);
    std::fprintf(stderr,"[rta-shadow-quality] %u\n",level);
    std::fflush(stderr);
}
inline std::atomic<unsigned> geometry{[](){
    auto v=os::env("RTA_GEOMETRY");
    return v.size()==1 && v[0]>='0' && v[0]<='3'?unsigned(v[0]-'0'):0u;
}()};
inline unsigned geometryLevel(){return nativeStartup?geometry.load():0u;}
inline void setGeometry(unsigned value){
    if(value>3)return;
    geometry.store(value);
    std::fprintf(stderr,"[rta-geometry] %u\n",value);
    std::fflush(stderr);
}
inline std::atomic<unsigned> settings{startup};
inline unsigned requested(){return settings.load(std::memory_order_relaxed);}
inline unsigned flags(){
    auto bits=requested()&~(nativeMode|grade);
    if(tone())bits|=grade; // Both adjustments use the same world mask.
    // Both legacy shadow flags represent the enhanced preset.
    if(bits&gpuShadows)bits|=castShadows;
    if(!nativeStartup)return bits&~(anisotropic|gpuShadows|nativeExtras);
    if(bits&castShadows)bits|=gpuShadows;
    return bits|renderer;
}
inline unsigned look(unsigned value){
    return (value&~1u)|unsigned((flags()&smooth)!=0);
}
inline void set(unsigned bits){
    bits=(normalize(bits)&~nativeMode)|(startup&nativeMode);
    settings.store(bits&mask,std::memory_order_relaxed);
    std::fprintf(stderr,"[rta-visual] %u\n",bits&mask);
    std::fflush(stderr);
}
} // namespace ps2::visual
