#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>

namespace engine::timing {
using Time=std::uint64_t;
inline constexpr Time never=std::numeric_limits<Time>::max();

// Positive ticks per second as a rational. Clock units belong to the host.
struct Rate {
    unsigned numerator,denominator;
    // Derive the fractional phase from the saved tick number. Restoring
    // a checkpoint therefore needs no extra clock state.
    constexpr std::uint64_t duration(std::uint64_t tick,std::uint64_t frequency)const{
        if(!numerator || !denominator || frequency>never/denominator)return 0;
        auto scaled=frequency*denominator;
        auto fraction=scaled%numerator;
        auto phase=((tick%numerator)*fraction)%numerator;
        return scaled/numerator+(phase+fraction>=numerator);
    }
};

// Fixed-step deadlines share a time domain and insertion order with any
// host callbacks. No display, interrupt or presentation event is required.
// The caller arms after the update so a rate change takes effect next tick.
class Scheduler {
    Time deadline_=never,order_{};
public:
    Time deadline()const{return deadline_;}
    Time order()const{return order_;}
    bool pending()const{return deadline_!=never;}
    void cancel(){deadline_=never;}
    void restore(Time deadline,Time order){deadline_=deadline;order_=order;}
    bool arm(Time anchor,Time completed,Time frequency,Rate rate,Time order=0){
        const Time step=rate.duration(completed,frequency);
        if(!step || frequency*rate.denominator<rate.numerator || step>=never-anchor)return false;
        restore(anchor+step,order);
        return true;
    }
    // Dispatch at most once. The deadline is consumed before the callback
    // so nested host polling cannot execute the same simulation step twice.
    template<class Update>
    bool dispatch(Time now,Time other,Time otherOrder,Update update){
        if(!pending() || deadline_>now || deadline_>other ||
           (deadline_==other && order_>=otherOrder))return false;
        auto due=deadline_;
        cancel();
        update(due);
        return true;
    }
};

// Real-time pacing is independent of deterministic simulation clock units.
struct Pacer {
    std::uint64_t deadline{};
    double remainder{};
    std::uint64_t next(std::uint64_t now,std::uint64_t frequency,Rate rate,double correction=0){
        if(!rate.numerator || !rate.denominator || !frequency)return now;
        const double period=frequency*(double(rate.denominator)/rate.numerator)*(1+std::clamp(correction,-.01,.01));
        if(!deadline || now>deadline+2*period || now+period<deadline){
            deadline=now;remainder=0;
        }else{
            remainder+=period;
            auto whole=std::uint64_t(remainder);
            deadline+=whole;
            remainder-=whole;
        }
        return deadline;
    }
};
}
