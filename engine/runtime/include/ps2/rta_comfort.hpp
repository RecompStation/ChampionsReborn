#pragma once
#include "ps2/os.hpp"
#include <atomic>
#include <fstream>
#include <mutex>

namespace ps2::comfort {
inline std::atomic<int> sensitivity{100}, vibration{100}, zoom{-1};
inline std::atomic<bool> mute{false}, toggleBlock{false}, focused{true};
inline std::atomic<bool> timestamps{false}, highlightGear{true}, weightWarning{true};
inline std::atomic<unsigned> resetInput{0};
inline std::string settingsPath;

// The launcher has already mapped both keyboard and controller bindings to L1.
// Keep raw input untouched outside gameplay, including tab changes in menus.
struct BlockLatch {
    bool down=false, held=false;
    unsigned generation=0;
    bool process(std::uint16_t &buttons, bool enabled, unsigned reset){
        constexpr unsigned block=1u<<10;
        const bool pressed=(buttons&block)!=0;
        const bool before=held;
        if(!enabled || generation!=reset)held=false;
        else if(pressed && !down)held=!held;
        down=pressed;
        generation=reset;
        if(enabled)buttons=(buttons&~block)|(held?block:0);
        return before!=held;
    }
};

// Shared by campaigns, separate from the character and world save data.
inline void load(){
    auto keys=os::env("PS2_KEYS");
    if(keys.empty() || os::env("RTA_INSTANCE").empty())return;
    auto path=os::path(keys).parent_path()/"comfort.ini";
    if(os::env("RTA_INSTANCE")=="1")settingsPath=os::utf8(path);
    std::ifstream file(path);
    int speed, strength, level, quiet, toggle;
    if(file>>speed>>strength>>level>>quiet>>toggle &&
       speed>=25 && speed<=200 && strength>=0 && strength<=100 &&
       level>=-1 && level<=2 && (quiet==0 || quiet==1) && (toggle==0 || toggle==1)){
        sensitivity=speed; vibration=strength; zoom=level; mute=quiet; toggleBlock=toggle;
        int clock=0;
        timestamps=(file>>clock) && clock==1;
        // Older profiles omit the two inventory preferences.
        int highlight=1, warning=1;
        highlightGear=!(file>>highlight) || highlight!=0;
        weightWarning=!(file>>warning) || warning!=0;
    }
}
inline void save(){
    if(settingsPath.empty())return;
    static std::mutex lock;
    std::lock_guard guard(lock);
    auto text=std::to_string(sensitivity.load())+" "+std::to_string(vibration.load())+" "+
        std::to_string(zoom.load())+" "+std::to_string(mute.load())+" "+
        std::to_string(toggleBlock.load())+" "+std::to_string(timestamps.load())+" "+
        std::to_string(highlightGear.load())+" "+std::to_string(weightWarning.load())+"\n";
    if(!os::replace_file(settingsPath,text.data(),text.size()))
        std::fprintf(stderr,"[options] Could not save comfort.ini\n");
}
inline void saveZoom(int value){
    if(value>=0 && value<=2 && zoom.exchange(value)!=value)save();
}
}
