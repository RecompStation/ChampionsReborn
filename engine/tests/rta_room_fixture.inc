// Shared emulated memory and room stubs for isolated authority tests.
#include "ps2/rta_fifth.hpp"
#include "ps2/rta_five.hpp"
#include <cassert>

namespace ps2 {
std::uint8_t g_ram[kRamSize],g_spr[kScratchpadSize];
bool g_watch_on=false;
unsigned g_watch_base{},g_watch_end{};
void watch_hit(unsigned,unsigned,const char*){std::abort();}
uint8_t slow_ld8(unsigned){std::abort();}
uint16_t slow_ld16(unsigned){std::abort();}
uint32_t slow_ld32(unsigned){std::abort();}
void st8_other(unsigned,uint8_t){std::abort();}
void st16_other(unsigned,uint16_t){std::abort();}
void st32_other(unsigned,uint32_t){std::abort();}
}

namespace ps2::room {
unsigned sequence=100;
