#pragma once
#include "ps2/system.hpp"
#include <bit>
#include <atomic>
#include <cstdlib>
#include <cstdint>
#include <string_view>

namespace ps2 {
inline std::atomic<float> rta_ratio{0};
// Keep legacy 0 and 1 stable in launcher profiles and display notifications.
namespace window_mode {
enum Mode { windowed=0, desktop=1, borderless=2, exclusive=3 };
inline constexpr const char* labels[]={"Windowed","Borderless Fullscreen","Borderless Windowed","Fullscreen"};
inline constexpr bool fullscreen(int mode){ return mode==desktop || mode==exclusive; }
inline constexpr int parse(const char* value,bool fallback=false){
    return value && value[0]>='0' && value[0]<='3' && !value[1] ? value[0]-'0' : int(fallback);
}
inline constexpr int cycle(int current,int delta){
    constexpr int order[]={exclusive,desktop,borderless,windowed};
    for(int i=0;i<4;++i)if(order[i]==current)return order[(i+delta+4)%4];
    return windowed;
}
inline constexpr unsigned pack(unsigned w,unsigned h,unsigned mode){
    return w | (h<<16) | (mode<<30);
}
}
inline std::atomic<unsigned> rta_resize{0};
inline float display_aspect() {
    if (float live=rta_ratio.load()) return live;
    if (!g_options.widescreen) return 4.f/3.f;
    static const float ratio=[](){
        if(const char *name=std::getenv("RTA_ASPECT")){
            const std::string_view aspect(name);
            if(aspect=="16:9") return 16.f/9.f;
            if(aspect=="16:10") return 1.6f;
            if(aspect=="32:9") return 32.f/9.f;
            if(aspect=="21:9") {
                const char *width=std::getenv("RTA_WIDTH"), *height=std::getenv("RTA_HEIGHT");
                if(width && height && std::atoi(height)>0){
                    float native=float(std::atoi(width))/std::atoi(height);
                    if(native>=2.3f && native<=2.41f)return native;
                }
                return 21.f/9.f;
            }
        }
        const char *w=std::getenv("RTA_WIDTH"), *h=std::getenv("RTA_HEIGHT");
        if (w && h && std::atoi(h)>0) {
            float value=float(std::atoi(w))/std::atoi(h);
            if (value>=1.5f && value<=2.5f) return value;
        }
        return 16.f/9.f;
    }();
    return ratio;
}
// Projection and inventory locations from No.47 and Switz0018's US v2.00
// widescreen research (PCSX2 patches, SLUS-20973_4028A55F).
inline std::uint32_t rta_projection(std::uint32_t original) {
    if (display_aspect()==4.f/3.f) return original;
    const float factor=display_aspect()*.75f;
    return std::bit_cast<std::uint32_t>((original==0x3f7fffffu || original==0x3f4cccccu) ? std::bit_cast<float>(original)/factor : std::bit_cast<float>(original)*factor);
}
inline std::uint32_t rta_inventory(std::uint32_t original,std::uint32_t wide) {
    if (display_aspect()==4.f/3.f) return original;
    const float t=(display_aspect()-4.f/3.f)*2.25f;
    const float x=std::bit_cast<float>(original);
    return std::bit_cast<std::uint32_t>(x+t*(std::bit_cast<float>(wide)-x)) & 0xffff0000u;
}
}
