#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

namespace engine::render {
using Id=std::uint32_t;
struct Material {Id texture,width,height;bool cutout;Id combine{};bool textureAlpha{};};
using Pixel=std::array<std::uint8_t,4>;
struct Image {
    Id w{},h{};
    std::span<const Pixel> rgba;
    Pixel sample(float u,float v)const{
        if(!std::isfinite(u) || !std::isfinite(v) || !w || !h || std::uint64_t(w)*h>rgba.size())return {255,255,255,255};
        auto wrap=[](float x,Id size){return std::min(size-1,Id((x-std::floor(x))*size));};
        return rgba[wrap(v,h)*w+wrap(u,w)];
    }
};

// A batch borrows its scene's texture views for the duration of submission.
// Texture slots are local to a scene, independent of residency and draw order.
struct MaterialBindings {
    std::uint64_t scene{};
    std::span<const Material> materials;
    std::span<const Image> images;
    Image image(Id material)const{
        if(material>=materials.size())return {};
        auto slot=materials[material].texture;
        return slot<images.size()?images[slot]:Image{};
    }
    bool resident(Id material)const{
        auto im=image(material);
        return im.w && im.h && im.w==materials[material].width &&
            im.h==materials[material].height && std::uint64_t(im.w)*im.h==im.rgba.size();
    }
};
}
