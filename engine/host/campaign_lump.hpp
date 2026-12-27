#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace ps2::campaign {
// The disc loader only relocates members whose data follows the previous
// member. Fixed campaign archives embed other files inside the WORLD but
// list them by name. Present the WORLD first, including for older caches.
inline bool worldFirst(std::vector<std::uint8_t>& bytes, unsigned offset, unsigned size) {
    auto word = [&](size_t at) {
        std::uint32_t value;
        std::memcpy(&value, bytes.data() + at, sizeof value);
        return value;
    };
    if (bytes.size() < 4 || offset > bytes.size() || size > bytes.size() - offset) return false;
    const auto count = word(0);
    if (!count || count > (bytes.size() - 4) / 12 || offset < 4 + count * 12) return false;
    size_t world = 0;
    unsigned previous = offset;
    for (unsigned i = 0; i < count; ++i) {
        const size_t row = 4 + 12 * i;
        const auto start = word(row + 4), length = word(row + 8);
        if (start > bytes.size() || length > bytes.size() - start) return false;
        if (start == offset && length == size && !world) world = row;
        else {
            if (start <= previous) return false;
            previous = start;
        }
    }
    if (!world) return false;
    std::rotate(bytes.begin() + 4, bytes.begin() + world, bytes.begin() + world + 12);
    return true;
}
}
