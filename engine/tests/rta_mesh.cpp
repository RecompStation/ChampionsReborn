// Compile as C++20 with engine/runtime/include on the include path.
#include "ps2/rta_mesh.hpp"
#include <cassert>

int main() {
    using namespace ps2::mesh;
    Quad ram[1024]{};
    const auto* data = reinterpret_cast<const unsigned char*>(ram);
    for (int i=0; i<4; ++i) ram[i][i] = std::bit_cast<unsigned>(1.f);
    for (unsigned top : {256u,635u}) {
        auto* in = ram+top;
        in[0][0] = 3;
        in[1][1] = 4;
        in[8] = {0x8001,1,1,0};
        in[9] = {0x8005,1,1,0};
        in[10] = {9,1,1,0};
        in[11] = {0,255,255,3};
        in[12] = {0,255,255,255};
        in[13] = {};
        constexpr unsigned count = 13;
        Quad output[count]{};
        output[0] = {0x8003,0x41ae4000,0x413f,0};
        output[4] = {32770,32768,1234,5678};
        output[8] = {32768,32772,0,0};
        output[12] = {32768,32768,0,0};
        auto* src = reinterpret_cast<const unsigned char*>(output);
        unsigned first = 1019-top;
        prepare(data,top,3);
        auto* result = packet(src,first,count);
        assert(result!=src && (read(result,0)[0]&0xffff0000u)==tag);
        // Native X is 32771 but the matching texture pass uses 32770.
        // Both passes must have byte-identical payloads, even within tolerance.
        assert(std::memcmp(result+16,src+16,sizeof(output)-16)==0);
        assert(read(result,0)[3]!=0);
        assert(output[4][0]==32770 && output[0][3]==0);
        assert(packet(src,first,count)==src);
        prepare(data,top,3);
        assert(packet(src,first,count-1)==src);
        prepare(data,top,3);
        output[8][1] += 4;
        assert(packet(src,first,count)==src);
        in[11][0] = 253;
        prepare(data,top,3);
        assert(!buffers[top==256].ready);
    }
}
