#pragma once
#include <cstdint>

namespace ps2::sandbox_motion {
// Read-only compressed tracks in otherwise unmapped guest space. Only
// generated RTA units install pages. Stores still use normal EE handling.
inline constexpr unsigned trackBase=0x16000000, pageSize=0x4000;
struct Page { const char *data; unsigned size; };
inline Page pages[512]{};
inline const char *track(std::uint32_t address,unsigned bytes){
    unsigned offset=address-trackBase;
    if(offset>=sizeof(pages)/sizeof(Page)*pageSize)return nullptr;
    auto page=pages[offset/pageSize];
    unsigned pos=offset%pageSize;
    return pos+bytes<=page.size ? page.data+pos : nullptr;
}
}
