#pragma once
#include <memory>
#include <span>
#include <cstdint>

namespace champions::video {
struct Format {
    unsigned width,height,rate,divisor;
};
struct Picture {
    // 8-bit planar 4:2:0. Spans remain valid until the next pull.
    std::span<const std::uint8_t> y,u,v;
    std::uint64_t index;
};
enum class Result { frame, end, error };
struct Decoder {
    virtual ~Decoder()=default;
    virtual Format format() const=0;
    virtual Result next(Picture& out)=0;
};
// The caller owns the compressed stream throughout playback.
std::unique_ptr<Decoder> mpeg2(std::span<const std::uint8_t> bytes);
}
