#pragma once
#include "ps2/rta_skill_adapter.hpp"
#include "ps2/rta_archive.hpp"
#include "ps2/system.hpp"
#include <unordered_map>
#include "champions/assets.hpp"

namespace ps2::skills {
// Quick-slot images are small independent glyphs. The inventory uses full
// framed medallions baked into seven sheets at the original node positions.
struct TreeArt {
    using Texture=champions::assets::Texture;
    using Bytes=std::vector<std::uint8_t>;
    std::array<Bytes,102> icons{};
    // Use the disc's own interlaced holder transfer and page palette. Invert
    // Texture::load's 8-bit tile addressing to isolate the medallion.
    static Bytes crop(lmp::Bytes holder,const Texture& page,int cx,int cy,bool emblem){
        const unsigned w=lmp::word(holder,1296),h=lmp::word(holder,1300);
        if(!w || w>64 || h>64 || holder.size()<1360+w*h*4)return {};
        Bytes out(holder.begin(),holder.end());
        std::array<unsigned,16384> offsets{};
        for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
            unsigned pos=y/32*8192+Texture::block(x/8,y/8)*256+((y/2)&3)*64+Texture::column(x,y)*4;
            offsets[pos/4]=1360+4*(y*w+x);
        }
        std::fill_n(out.begin()+224,1024,0);
        std::fill_n(out.begin()+1360,w*h*4,0);
        std::unordered_map<unsigned,unsigned> palette;
        constexpr bool pal=rta_layout::pal;
        const int rx=pal?26:32,ry=pal?49:43;
        if(cx<rx || cy<ry || cx+rx>int(page.width) || cy+ry>int(page.height))return {};
        for(int row=-ry;row<ry;row++){
            unsigned v=cy+row,src=v/2+(v%2)*(page.height/2);
            for(int col=-rx;col<(pal?41:51) && cx+col<int(page.width);col++){
                float u=(col+.5f)/rx,t=(row+.5f)/ry;
                // The empty rank socket is part of the page. The live number,
                // learned overlay and selection glow are separate game draws.
                float dx=(col-rx)/(.55f*rx),dy=(row+.67f*ry)/(.41f*ry);
                bool frame=u*u+1.53f*t*t<=1.f || (std::abs(u)<=.28f && std::abs(t)<=.98f);
                if(!frame && (emblem || dx*dx+dy*dy>1.f))continue;
                auto p=page.rgba[src*page.width+cx+col];
                unsigned rgb=p[0]|p[1]<<8|p[2]<<16;
                auto [it,fresh]=palette.try_emplace(rgb,unsigned(palette.size()+1));
                unsigned i=it->second;
                if(i>255)return {};
                if(fresh){
                    unsigned a=224+4*((i&~24u)|((i&8)<<1)|((i&16)>>1));
                    // The original holder draw modulates RGB by 255/128.
                    for(unsigned k=0;k<3;k++)out[a+k]=emblem?p[k]:(p[k]+1)/2;
                    out[a+3]=128;
                }
                unsigned x=col+(pal?27:34),line=row+(pal?54:48);
                unsigned y=emblem?line:line/2+(line%2)*(pal?52:46);
                unsigned lane=Texture::column(x^(((y>>1 ^ y>>2)&1)*4),y);
                unsigned at=offsets[y/64*2048+Texture::block(x/16,y/16)*64+((y/4)&3)*16+lane];
                if(at)out[at+((x&8)>>2)+((y&2)>>1)]=i;
            }
        }
        return out;
    }
    explicit TreeArt(bool emblem=false){
        lmp::Archive archive("inventry");
        auto holder=archive.get("spellholdmid.tex");
        if(holder.size()!=(rta_layout::pal?9840:10384))return;
        constexpr const char* names[]={"barbarian","cleric","shadowknight","ranger","wizard","berserker","shaman"};
        for(unsigned j=0;j<7;j++){
            Texture page;
            try{page.load(archive.get(std::string("skilltree")+names[j]+".tex"));}
            catch(const std::runtime_error&){continue;}
            for(unsigned i=0;i<nativeCount[j];i++){
                unsigned node=original(j)+40*i,id=ld32(node+8);
                if(ld8(node)!=1 || !id || id>=icons.size() || !icons[id].empty())continue;
                unsigned x=ld32(node+32),y=ld32(node+36);
                if(x>320 || y>900)continue;
                int cx=int(x)+25,cy=int(y)+27;
                if(rta_layout::pal){cx=(cx*4+2)/5;cy=(cy*8+3)/7;}
                icons[id]=crop(holder,page,cx,cy,emblem);
            }
        }
    }
};
inline unsigned treeTexture(unsigned id,bool emblem=false){
    auto skill=registry().find(id);
    unsigned glyph=!skill?id:skill->icon?skill->icon:
        (skill->attribute() || skill->type==10)?51:skill->donor();
    // The menu sprite uses linear scanlines, unlike the inventory holder.
    static const TreeArt inventory,menu(true);
    const auto& art=emblem?menu:inventory;
    if(glyph>=art.icons.size() || art.icons[glyph].empty())return 0;
    // Keep active inventory draws resident until their list has been consumed.
    constexpr unsigned start=0x10000,stride=0x2900,count=(bank-start)/stride;
    struct Slot {unsigned glyph;std::uint64_t tick;};
    static_assert(stride>=10384);
    static Slot slots[count]{};
    unsigned key=glyph+(emblem?102:0);
    unsigned best=count;
    auto now=frame_count();
    for(unsigned i=0;i<count;i++){
        unsigned dst=start+stride*i;
        auto& s=slots[i];
        if(s.glyph==key && ld32(dst+16)==dst+128){
            s.tick=now;
            return dst;
        }
        if(s.glyph && s.tick<=now && now-s.tick<=2)continue;
        if(s.glyph && ld32(dst+16)!=dst+128)s={};
        if(!s.glyph && std::any_of(g_ram+dst,g_ram+dst+stride,[](auto v){return v!=0;}))continue;
        if(best==count || s.tick<slots[best].tick)best=i;
    }
    if(best==count)return 0;
    unsigned dst=start+stride*best;
    auto& bytes=art.icons[glyph];
    std::memcpy(g_ram+dst,bytes.data(),bytes.size());
    st32(dst+16,dst+128);
    st32(dst+28,~0u);
    slots[best]={key,now};
    return dst;
}
}
