#pragma once
#include "ps2/rta_comfort.hpp"
#include <SDL.h>
#include <algorithm>
#include <cstdint>

namespace ps2::comfort {
// Only the SDL thread inspects the window. Audio callbacks read the snapshot.
inline void updateFocus(SDL_Window *window) {
    if (!window) return;
    const auto flags = SDL_GetWindowFlags(window);
    focused.store((flags & SDL_WINDOW_INPUT_FOCUS) && !(flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN)),
                  std::memory_order_relaxed);
}

inline bool backgroundMuted() {
    return mute.load(std::memory_order_relaxed) && !focused.load(std::memory_order_relaxed);
}

// Apply after mixing so a muted window keeps draining its queues and clocks.
// Fade on focus changes over 5 ms at 48 kHz to avoid a click.
struct FocusGain {
    static constexpr int full = 240;
    int gain = -1;
    void apply(std::int16_t *stereo, std::size_t frames) {
        const int target = backgroundMuted() ? 0 : full;
        if (gain < 0) gain = target;
        while (gain != target && frames) {
            gain += target ? 1 : -1;
            stereo[0] = static_cast<std::int16_t>(stereo[0] * gain / full);
            stereo[1] = static_cast<std::int16_t>(stereo[1] * gain / full);
            stereo += 2;
            --frames;
        }
        if (!gain) std::fill_n(stereo, frames * 2, 0);
    }
};
}
