#pragma once
#include "ps2/rta_comfort.hpp"
#include <chrono>

#include "memory.hpp"
#include "rta_room.hpp"

namespace ps2::newGear {
void beginIcon();
void finishIcon(unsigned bag,unsigned cell,bool selected);

// Presentation state only. Keep the bag index, including duplicate copies of
// the same item, independent of both the sorted grid and the saved descriptor.
struct Mark {
    unsigned definition;
    std::uint64_t attributes;
};
struct Bag {
    Mark slots[64]{};
    unsigned epoch{};
    bool online{};
};
inline thread_local Bag pending[8][2];

inline Bag *lookup(unsigned bag) {
    const unsigned party = room::regional(0x4d8af0, 0x4da3f0);
    const unsigned offset = bag - party - 0x130;
    const unsigned seat = offset / 0x4c30;
    const unsigned group = offset % 0x4c30;
    // Only the two equipment bags. Reject merchant grids and consumables.
    if (seat >= 4 || (group != 0 && group != 0x1208)) return nullptr;
    const unsigned actor = ld32(party + seat * 0x4c30 + 0x43d8);
    if (!actor) return nullptr; // Character creation and pre-spawn imports.
    const unsigned owner = seat == 3 ? room::markerSeat(actor) : seat;
    if (owner >= 8) return nullptr;
    auto& state = pending[owner][group != 0];
    const auto& access = room::saveAccess;
    if (state.online != access.network || state.epoch != access.nativeEpoch) {
        state = {};
        state.online = access.network;
        state.epoch = access.nativeEpoch;
    }
    return &state;
}

// The successful append returns the unsorted bag index. Retain the source
// descriptor too so only its matching ground grant can request an equip.
struct Addition { unsigned bag,index,source; };
inline thread_local Addition addition{};
inline void acquired(unsigned bag, unsigned index, unsigned source=0) {
    addition={bag,index,source};
    if (index >= 64) return;
    if (auto state = lookup(bag)) {
        const unsigned item = bag + index * 72;
        state->slots[index] = {ld32(item), ld64(item + 8)};
    }
}

inline void removed(unsigned bag, unsigned index) {
    const unsigned count = ld32(bag + 4608);
    if (index >= count || count > 64) return;
    if (auto state = lookup(bag)) {
        for (unsigned i = index + 1; i < count; ++i)
            state->slots[i - 1] = state->slots[i];
        state->slots[count - 1] = {};
    }
}

// Fade the native sprite colour to gold and back once every 1.2 seconds.
// Keep the original opacity, including during inventory transitions.
inline unsigned pulse(unsigned rgba, std::chrono::steady_clock::time_point now =
                          std::chrono::steady_clock::now()) {
    using namespace std::chrono;
    const auto phase = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1200;
    const unsigned t = static_cast<unsigned>(phase <= 600 ? phase : 1200 - phase);
    const unsigned weight = t * t * (1800 - 2 * t) / 360000;
    const auto blend = [weight](unsigned value, unsigned gold) {
        return ((value & 255u) * (600 - weight) + gold * weight + 300) / 600;
    };
    return (rgba & 0xff000000u) | (blend(rgba >> 16, 0x40) << 16) |
           (blend(rgba >> 8, 0xb0) << 8) | blend(rgba, 0xff);
}

inline bool highlighted(unsigned bag, unsigned cell, bool inspected) {
    auto state = lookup(bag);
    if (!state || !cell) return false;
    const unsigned index = ld16(cell + 34);
    if (index >= 64 || index >= ld32(bag + 4608)) return false;
    auto &mark = state->slots[index];
    if (!mark.definition) return false;
    const unsigned item = bag + index * 72;
    if (inspected || mark.definition != ld32(item) || mark.attributes != ld64(item + 8)) {
        mark = {};
        return false;
    }
    return comfort::highlightGear && mark.definition == ld32(cell);
}

} // namespace ps2::newGear
