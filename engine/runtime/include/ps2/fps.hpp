#pragma once
#include "ps2/os.hpp"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>

namespace ps2::fps {
inline std::atomic<bool>& enabled(){
    static std::atomic<bool> on{os::env("RTA_FPS")=="1"};
    return on;
}

// Count successful surface presentations, including interpolated frames.
// Completion may run on the submit thread. Only the display thread samples.
struct Meter {
    using Clock=std::chrono::steady_clock;
    std::atomic<unsigned> frames{};
    Clock::time_point start{};
    unsigned previous{};
    int value=-1;
    bool active=false;

    bool update(bool show,Clock::time_point now){
        if(!show){active=false;return false;}
        const auto count=frames.load(std::memory_order_relaxed);
        const double seconds=std::chrono::duration<double>(now-start).count();
        if(active && seconds<0.5)return false;
        const int next=active && seconds<2 ? int((count-previous)/seconds+0.5) : -1;
        start=now;
        previous=count;
        const bool changed=!active || next!=value;
        value=next;
        active=true;
        return changed;
    }
};

constexpr int width=47,height=11;
inline int scale(unsigned h){return h>=1800?4:h>=1200?3:h>=720?2:1;}

// Small 5x7 glyphs independent of game fonts, language and UI resolution.
template<class Paint>
void glyphs(int value,Paint paint){
    static constexpr unsigned char rows[][7]={
        {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
        {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
        {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
        {14,17,17,15,1,1,14},{31,16,16,30,16,16,16},{30,17,17,30,16,16,16},
        {15,16,16,14,1,1,30},{0,0,0,14,0,0,0}};
    char text[8]=" -- FPS";
    if(value>=0)std::snprintf(text,sizeof text,"%3d FPS",value>999?999:value);
    for(int i=0;i<7;i++){
        char c=text[i];
        if(c==' ')continue;
        auto& glyph=rows[c=='F'?10:c=='P'?11:c=='S'?12:c=='-'?13:c-'0'];
        for(int y=0;y<7;y++)for(int x=0;x<5;x++)
            if(glyph[y]&(16>>x))paint(3+i*6+x,2+y);
    }
}
}
