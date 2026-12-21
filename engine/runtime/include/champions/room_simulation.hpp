#pragma once

namespace champions::room {
// Owned by the game thread. The PAL framebuffer and disc stay PAL.
inline bool usTiming = false;
inline bool palClock(bool pal) { return pal && !usTiming; }
}
