#pragma once
#include "ps2/rta_type_data.hpp"
#include "champions/assets.hpp"
#include <algorithm>
#include <memory>

namespace ps2::type {
// Both faces live on a single progressive page. No system fonts, external
// files or per-frame rasterization. Prompts use a separate colour page.
inline const auto& atlas(){
    static const auto page=[]{
        auto t=std::make_shared<champions::assets::Texture>();
        t->width=640;t->height=height;
        t->rgba.resize(t->width*t->height);
        auto src=coverage;
        for(auto& face:faces)for(auto& g:face){
            unsigned left=0;
            champions::assets::Pixel p{};
            for(unsigned y=g.y;y<g.y+g.h;++y)for(unsigned x=g.x;x<g.x+g.w;++x){
                if(!left){
                    unsigned v=*src++;
                    left=(v==0 || v==128 || v==255)?1+*src++:1;
                    auto ink=std::uint8_t(v>128?(v-128)*255/127:0);
                    p={ink,ink,ink,std::uint8_t(std::min(255u,v*2))};
                }
                t->rgba[y*t->width+x]=p;
                --left;
            }
        }
        return t;
    }();
    return page;
}

} // namespace ps2::type
