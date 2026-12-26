#pragma once
#include "ps2/memory.hpp"
#include <bit>
#include <cstdio>

namespace ps2 {
// Headless fixture only. Move and heal the test hero, leaving the entire
// actor pool, damage, death callbacks and quest state to the game.
inline void clear_test_step() {
    if (!campaign::kelethin.selected.load()) return;
#ifdef PS2_KELETHIN_EU
    constexpr bool eu = true;
#else
    constexpr bool eu = false;
#endif
    const unsigned frame = unsigned(frame_count());
    const unsigned start = eu ? 5150 : 4150;
    const unsigned party = eu ? 0x4da3f0 : 0x4d8af0;
    static const bool shop = os::env("RTA_CLEAR_TEST") == "gear";
    if (shop) {
        // Fund a disposable hero once, before talking to the merchant.
        if (frame == start - 800 && ld32(party + 228) == 500)
            st32(party + 228, 5000);
        return;
    }
    if (frame < start || frame > start + 3800) return;
    const unsigned actor = ld32(party + 0x43d8);
    auto read = [](unsigned a) { return std::bit_cast<float>(ld32(a)); };
    if (actor < 0x100000 || actor > 0x1fff800 || !(read(party + 172) > 0)) return;
    // Resume the controller-only lift replay beside Thareil.
    if (frame == start + 3800) {
        st32(actor + 16, std::bit_cast<unsigned>(eu ? -1221.44f : -1246.85f));
        st32(actor + 20, std::bit_cast<unsigned>(eu ? -1415.63f : -1384.42f));
        st32(actor + 24, std::bit_cast<unsigned>(61.f));
        return;
    }
    const unsigned pool = eu ? 0x64cec0 : 0x64a4c0;
    const unsigned goblin = eu ? 5317792 : 5309024;
    static unsigned previous = 0;
    for (unsigned i = 0; i < 52; ++i) {
        const unsigned p = pool + i * 1280;
        if (ld32(p + 72) != goblin || ld8(p + 560) != i || !(read(p + 552) > 0)) continue;
        if (previous != p || frame % 250 == 0)
            std::fprintf(stderr, "[sweep] frame=%u slot=%u hp=%.1f player=%.1f max=%.1f xyz=%.0f,%.0f,%.0f\n",
                frame,i,read(p+552),read(party+172),read(party+176),read(p+16),read(p+20),read(p+24));
        previous = p;
        st32(party + 172, ld32(party + 176));
        st32(actor + 16, std::bit_cast<unsigned>(read(p+16) - 18.f));
        st32(actor + 20, ld32(p+20));
        st32(actor + 24, ld32(p+24));
        st16(actor + 56, 0);
        return;
    }
    if (previous) {
        std::fprintf(stderr, "[sweep] finished frame=%u\n", frame);
        previous = 0;
    }
}
}
