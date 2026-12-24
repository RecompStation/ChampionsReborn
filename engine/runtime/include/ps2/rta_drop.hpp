#pragma once
namespace ps2::drop {
    // Unused tail of the private skill sprite bank, below the next bank.
    constexpr unsigned start=0x10000+(0x40000-0x10000)/0x2900*0x2900, stride=0x900;
    static_assert(start+3*stride<=0x40000);
    constexpr bool icon(unsigned p){
        return p>=start && p<start+3*stride && (p-start)%stride==0;
    }
    // Keep adjacent slices on the same boundary, including on PAL.
    struct Slice {float x,y,X,Y;};
    inline thread_local Slice slice{};
    // The disc font has fixed metrics. Scale the completed glyph corners
    // around the GS origin, leaving depth and texture coordinates intact.
    struct TextScale {
        bool active{};
        int dx{},dy{};
        unsigned operator()(unsigned xy)const{
            int x=32768+dx+(int(xy&65535)-32768)/2;
            int y=32768+dy+(int(xy>>16)-32768)/2;
            return unsigned(x)|(unsigned(y)<<16);
        }
    };
    inline thread_local TextScale text;
}
