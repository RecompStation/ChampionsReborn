#pragma once
#include <atomic>

namespace ps2 {
// Running state packs the party size and number of confirmed devices.
inline constexpr unsigned assignmentDuplicate=0x100, assignmentDone=0x200, assignmentCancelled=0x400;
inline std::atomic<unsigned> rtaAssignment{0};
inline std::atomic<unsigned long long> assignmentFrame{0};

// Low byte is the vacated guest index, high byte the previous last index.
inline std::atomic<unsigned> rtaVacatedSeat{0};
}
