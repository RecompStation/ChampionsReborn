#pragma once
#include "ps2/os.hpp"
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <mutex>

namespace ps2::comfort {
inline std::atomic<int> sensitivity{100}, vibration{100}, zoom{-1};
inline std::atomic<bool> mute{false}, toggleBlock{false}, focused{true};
inline std::atomic<bool> timestamps{false}, models3D{false}, highlightGear{true}, weightWarning{true};
inline std::atomic<unsigned> resetInput{0};
inline std::string settingsPath;
inline std::atomic<bool> holdAttack{false};
inline unsigned rawButtons[4]{};
struct PickupHold {
    unsigned press=0,ticks=0;
    bool down=false;
    void sample(bool pressed,bool active){
        if(!active || !pressed)ticks=0;
        else if(!down){++press;ticks=1;}
        else if(ticks && ticks<120)++ticks;
        down=pressed;
    }
};
inline PickupHold pickup[4];

// Track actual active time. Don't count load stalls, paused menus or time
// spent out of focus. Save snapshots carry the clock at the time of writing.
struct HeroStats {
    std::uint64_t kills{},bosses{},deaths{},gold{};
    std::uint64_t onlineKills{},onlineBosses{};
    double distance{};
    unsigned actor{};
    float x{},y{},z{};
    bool alive{};
    void sample(unsigned id,bool living,float a,float b,float c){
        if(actor==id && id && alive){
            if(!living)++deaths;
            else{
                const double step=std::hypot(a-x,b-y,c-z);
                // Ignore warps, map changes and invalid coordinates.
                if(step<12)distance+=step;
            }
        }
        actor=id;alive=living;x=a;y=b;z=c;
    }
};
struct PlayClock {
    HeroStats heroes[4]{};
    unsigned completed=0;
    unsigned peakParty=0;
    using Clock=std::chrono::steady_clock;
    Clock::time_point last{};
    Clock::duration elapsed{};
    unsigned epoch=1;
    void reset(){*this=PlayClock{.epoch=epoch+1};}
    void tick(bool active){
        auto now=Clock::now();
        if(active && last!=Clock::time_point{} && now-last<std::chrono::seconds(1))
            elapsed+=now-last;
        last=active?now:Clock::time_point{};
    }
    std::string snapshot() const {
        std::string result=std::to_string(epoch)+" "+std::to_string(
            std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
        result+=" "+std::to_string(completed);
        for(auto& h:heroes)
            for(auto n:{h.kills,h.bosses,h.deaths,h.gold,std::uint64_t(h.distance)})
                result+=" "+std::to_string(n);
        // Append to the original 23-field receipt so historical saves keep
        // their counter offsets. Party size is a maximum, never a delta.
        result+=" "+std::to_string(peakParty);
        for(auto& h:heroes)
            result+=" "+std::to_string(h.onlineKills)+" "+std::to_string(h.onlineBosses);
        return result;
    }
};
inline PlayClock playClock;

struct AttackRepeat {
    unsigned ticks=0;
    bool down=false, armed=false, pulse=false;
    bool process(std::uint16_t &buttons,bool enabled){
        constexpr unsigned attack=1u<<14; // Cross
        const bool pressed=buttons&attack, previous=pulse;
        if(!pressed || !enabled){armed=false;ticks=0;}
        else if(!down)armed=true;
        down=pressed;
        // Keep the release visible through a half-rate gameplay update.
        pulse=armed && ++ticks>=15;
        if(pulse){buttons&=~attack;if(ticks>=17)ticks=7;}
        return pulse || previous;
    }
};

// The launcher has already mapped both keyboard and controller bindings to R1.
// Keep raw input untouched outside gameplay, including tab changes in menus.
struct BlockLatch {
    bool down=false, held=false;
    unsigned generation=0;
    bool process(std::uint16_t &buttons, bool enabled, unsigned reset){
        constexpr unsigned block=1u<<11;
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
        int repeat=0;
        holdAttack=(file>>repeat) && repeat==1;
        int models=0;
        models3D=(file>>models) && models==1;
    }
}
inline void save(){
    if(settingsPath.empty())return;
    static std::mutex lock;
    std::lock_guard guard(lock);
    auto text=std::to_string(sensitivity.load())+" "+std::to_string(vibration.load())+" "+
        std::to_string(zoom.load())+" "+std::to_string(mute.load())+" "+
        std::to_string(toggleBlock.load())+" "+std::to_string(timestamps.load())+" "+
        std::to_string(highlightGear.load())+" "+std::to_string(weightWarning.load())+" "+std::to_string(holdAttack.load())+" "+std::to_string(models3D.load())+"\n";
    if(!os::replace_file(settingsPath,text.data(),text.size()))
        std::fprintf(stderr,"[options] Could not save comfort.ini\n");
}
inline void saveZoom(int value){
    if(value>=0 && value<=2 && zoom.exchange(value)!=value)save();
}
}
