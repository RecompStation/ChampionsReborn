#pragma once
#include "champions/frame.hpp"
#include "ps2/rta_bridge.hpp"
#include <memory>
#include <string_view>
#include <mutex>
#include <unordered_map>
#include <cstring>

namespace ps2::ui {
using Texture=champions::assets::Texture;
using Bytes=champions::assets::Bytes;
// Loading art outlives the game archive buffer. Retain only the decoded
// loading LMP entries, selected by the disc actually being streamed.
struct Loading {
    struct Art {unsigned dims{},size{};std::shared_ptr<Texture> image;};
    Art entries[9]{};
    std::mutex mutex;
    template<class Read> void observe(Bytes header,Read read){
        if(header.size()<2048)return;
        auto word=[&](unsigned offset){return champions::assets::word(header,offset);};
        unsigned count=word(0);
        if(!count || count>8)return;
        for(unsigned i=0;i<count;i++){
            unsigned key=word(4+i*12),at=word(8+i*12),size=word(12+i*12);
            if(key<4+count*12 || key>=1024 || at>1048576 || size<128 || size>524288)continue;
            std::string_view name(reinterpret_cast<const char*>(header.data()+key),32);
            name=name.substr(0,name.find(char(0)));
            unsigned slot=8;
            if(name!="shot.tex"){
                if(count!=8 || !(name.starts_with("scrollbar") || name.starts_with("titleload")))continue;
                slot=i;
            }
            std::vector<std::uint8_t> bytes(size);
            if(!read(at,bytes))continue;
            auto dims=champions::assets::word(bytes,0);
            if(!(dims&65535) || (dims&65535)>1024 || (dims>>16)>512)continue;
            auto image=std::make_shared<Texture>();
            try{image->load(bytes);}catch(const std::runtime_error&){continue;}
            std::lock_guard guard(mutex);
            entries[slot]={dims,unsigned(champions::assets::word(bytes,4)>>16)*16,image};
        }
    }
    std::shared_ptr<Texture> match(unsigned dims,unsigned size,bool second){
        std::lock_guard guard(mutex);
        for(auto& entry:entries)if(entry.dims==dims && entry.size==size){
            if(second && &entry==&entries[1])continue;
            return entry.image;
        }
        return {};
    }
};
inline Loading loading;
inline std::shared_ptr<const Texture> white(){
    static const auto pixel=[]{
        auto t=std::make_shared<Texture>();
        t->width=t->height=1;t->rgba.push_back({255,255,255,255});return t;
    }();
    return pixel;
}
struct Sprite {
    std::shared_ptr<const Texture> image;
    unsigned color;
    unsigned x,y,u,v,X,Y,U,V;
    unsigned left,top,right,bottom,layer{};
    bool label{};
};
using LayerQuad=champions::display::LayerQuad;
inline champions::display::Widget widget(const Sprite& q){
    return {q.image,q.color,(int(q.x)-32768)/16.f,(int(q.y)-32768)/16.f,
        (int(q.u)-4)/16.f,q.v/16.f,(int(q.X)-32768)/16.f,(int(q.Y)-32768)/16.f,
        (int(q.U)-4)/16.f,q.V/16.f,q.left,q.top,q.right,q.bottom,q.layer,q.label};
}
struct List : champions::display::SceneLayer {
    unsigned bank{};
    unsigned worldGain{128};
    bool inventoryGrid{},opening{},originalEffect{},scriptedVideo{},originalInventory{},primeInventory{},seedInventory{};
};
using Exchange=champions::display::FrameMailbox<List>;
inline Exchange exchange;
struct Source : champions::display::Resources<std::uint64_t,std::shared_ptr<Texture>> {
    List pending;
    // Disc-owned TEX for static interface art. Relocation can change
    // transfer destinations, so identify uploads by their image and CLUT
    // data. Modified palettes and generated glyphs remain distinct.
    struct Art {std::shared_ptr<Texture> image;unsigned uses{};};
    std::unordered_map<std::uint64_t,Art> art;
    unsigned artPixels{},artHits{};
    std::unordered_map<std::uint64_t,Art*> knownArt;
    void clearArt(){
        knownArt.clear();art.clear();artPixels=artHits=0;
    }
    // The declared length sometimes includes a trailing FINISH packet.
    // Apply the same payload boundary to resident and archive versions.
    static Bytes payload(Bytes bytes){
        for(std::size_t pos=0;pos+16<=bytes.size();){
            auto count=champions::assets::word(bytes,pos)&32767;
            if(!count || count>(bytes.size()-pos-16)/16)break;
            if((champions::assets::word(bytes,pos+4)>>26&3)==0 && champions::assets::word(bytes,pos+24)==0x62)
                return bytes.first(pos);
            pos+=16+count*16;
        }
        return bytes;
    }
    static std::uint64_t imageKey(Bytes bytes,unsigned dims){
        std::uint64_t hash=dims;
        unsigned uploads=0;
        for(std::size_t at=0;at+16<=bytes.size();){
            auto n=(champions::assets::word(bytes,at)&32767)*16;
            auto kind=champions::assets::word(bytes,at+4)>>26&3;
            if(!n || n>bytes.size()-at-16)break;
            at+=16;
            if(kind==2){
                ++uploads;
                hash=(hash^n)*1099511628211ull;
                for(auto v:bytes.subspan(at,n))hash=(hash^v)*1099511628211ull;
            }else if(kind!=0)return 0;
            at+=n;
        }
        return uploads?hash:0;
    }
    void loadArt(Bytes archive){
        if(archive.size()<16)return;
        auto word=[&](unsigned at){return champions::assets::word(archive,at);};
        unsigned count=word(0);
        if(count>512 || count>(archive.size()-4)/12)return;
        for(unsigned i=0;i<count && art.size()<1024;i++){
            auto name=word(4+12*i),at=word(8+12*i),size=word(12+12*i);
            if(name>=archive.size() || at>archive.size() || size>archive.size()-at || size<32)continue;
            std::string_view s(reinterpret_cast<const char*>(archive.data()+name),
                               std::min<std::size_t>(archive.size()-name,96));
            auto stop=s.find(char(0));
            if(stop==s.npos || !s.substr(0,stop).ends_with(".tex"))continue;
            auto dims=word(at),start=word(at+16),length=(word(at+4)>>16)*16;
            if(start<32 || start>size || !length || length>size-start ||
               !(dims&65535) || !(dims>>16) || (dims&65535)>1024 || (dims>>16)>1024 ||
               artPixels+(dims&65535)*(dims>>16)>(2u<<20))continue;
            auto body=payload(archive.subspan(at+start,length));
            auto key=imageKey(body,dims);
            if(!key || art.contains(key))continue;
            auto image=std::make_shared<Texture>();
            try{image->load(archive.subspan(at,start+body.size()));}catch(const std::runtime_error&){continue;}
            artPixels+=unsigned(image->rgba.size());
            art.emplace(key,Art{image});
        }
    }
    // Resident data may be rewritten in place. Match the entire payload,
    // including the palette, before skipping the serial hash.
    struct RecentPayload {
        unsigned dims{};
        std::uint64_t key{};
        std::vector<std::uint8_t> copy;
    };
    std::array<RecentPayload,4> recent{};
    unsigned nextPayload{};
    std::uint64_t payloadKey(Bytes bytes,unsigned dims){
        const bool cache=bytes.size()>=256 && bytes.size()<=65536;
        if(cache)for(auto& entry:recent)
            if(entry.dims==dims && entry.copy.size()==bytes.size() &&
               !std::memcmp(entry.copy.data(),bytes.data(),bytes.size()))return entry.key;
        std::uint64_t key=dims;
        for(auto b:bytes)key=(key^b)*1099511628211ull;
        if(cache){
            auto& entry=recent[nextPayload++%recent.size()];
            entry.copy.assign(bytes.begin(),bytes.end());
            entry.dims=dims;
            entry.key=key;
        }
        return key;
    }
    std::shared_ptr<Texture> decode(Bytes bytes,unsigned dims){
        if(bytes.empty() || bytes.size()>1048576 || !(dims&65535) || !(dims>>16) ||
           (dims&65535)>1024 || (dims>>16)>1024)return {};
        bytes=payload(bytes);
        const auto key=payloadKey(bytes,dims);
        if(auto value=find(key))return *value;
        if(!art.empty()){
            if(auto hit=knownArt.find(key);hit!=knownArt.end()){
                ++artHits;++hit->second->uses;
                return hit->second->image;
            }
            auto found=art.find(imageKey(bytes,dims));
            if(found!=art.end()){
                if(knownArt.size()<2048)knownArt.emplace(key,&found->second);
                ++artHits;++found->second.uses;
                return found->second.image;
            }
        }
        auto area=(dims&65535)*(dims>>16);
        if(pending.decodedPixels+area>(4u<<20))return {};
        pending.decodedPixels+=area;
        auto tex=std::make_shared<Texture>();
        // Rebase a resident TEX to a private asset header without modifying
        // the original. Palette changes and glyph remaps change the cache key.
        std::vector<std::uint8_t> image(32+bytes.size());
        std::memcpy(image.data(),&dims,4);
        image[16]=32;
        std::memcpy(image.data()+32,bytes.data(),bytes.size());
        try{tex->load(image);}catch(const std::runtime_error&){return {};}
        reserve(unsigned(tex->rgba.size()),[](auto,const auto& image){return image->rgba.size();});
        lastUse[key]=++clock;
        residentPixels+=unsigned(tex->rgba.size());
        cache.emplace(key,tex);
        return tex;
    }
    // A ripple patch is 32 signed height rows. The final row and column
    // supply neighbouring heights for the refracted texture coordinates.
    void surface(Bytes rows,const float (&m)[16],unsigned color,const std::shared_ptr<Texture>& image){
        if(!image || rows.size()!=32*80 || pending.water.size()+900>32768)return;
        for(auto v:m)if(!std::isfinite(v))return;
        auto height=[&](unsigned x,unsigned y){
            // WORLD advances one row along world X. The column at
            // offset 30 meets column zero of the next cell along Y.
            auto at=x*80+16+2*y;
            return float(std::int16_t(rows[at]|rows[at+1]<<8))/16;
        };
        LayerQuad::Corner points[31][31]{};
        for(unsigned y=0;y<=30;y++)for(unsigned x=0;x<=30;x++){
            auto z=height(x,y);
            auto dot=[&](unsigned k){return z*m[k]+(4*x)*m[4+k]+(4*y+4)*m[8+k]+m[12+k];};
            float w=dot(3);
            if(!(w>.01f))continue;
            float a=dot(0)/w,b=dot(1)/w,d=std::ldexp(dot(2)/w,-46)/65535;
            if(!(std::abs(a)<8192 && std::abs(b)<8192 && d>0 && d<=1))continue;
            points[y][x]={a,b,image->width*.5f+(z-height(x,y+1))/16,
                image->height*.5f+(z-height(x+1,y))/16,color,d};
        }
        for(unsigned y=0;y<30;y++)for(unsigned x=0;x<30;x++){
            LayerQuad q{{points[y+1][x],points[y][x],points[y+1][x+1],points[y][x+1]},image};
            if(q.p[0].z && q.p[1].z && q.p[2].z && q.p[3].z){
                q.depth=(q.p[0].z+q.p[1].z+q.p[2].z+q.p[3].z)*.25f;
                pending.water.push_back(q);
            }
        }
    }
    void mapRows(Bytes bytes,const std::shared_ptr<Texture>& image,unsigned left,unsigned n,
                 float ox,float oy,float ux,float uy,float vx,float vy){
        if(!image || image->width<10 || image->height<10 || left>=216 || n>216-left)return;
        if(!(std::abs(ox)<8192 && std::abs(oy)<8192 && std::abs(ux)+std::abs(uy)<256 &&
             std::abs(vx)+std::abs(vy)<256))return;
        const auto rows=bytes.size()/432;
        if(rows<2 || n<2)return;
        // One contiguous allocation for the visible grid, bounded even
        // when multiple strips arrive before the display field closes.
        auto& map=pending.map;
        const auto needed=map.size()+(rows-1)*(n-1);
        if(needed>map.capacity())
            map.reserve(std::min<std::size_t>(8192,std::max(needed,2*map.capacity())));
        for(unsigned row=1;row<rows;++row){
            unsigned line=432*row+2*left,last=line-432;
            for(unsigned i=0;i+1<n;i++){
                if(map.size()>=8192)return;
                // The atlas is a grid of ten-texel cells. Low terrain
                // bits select the edge, upper bits orient the tile.
                unsigned cell=line+2*(i+1);
                unsigned code=bytes[cell],col=code&31,tile=bytes[cell+1]&15;
                if(col>=image->width/10 || tile>=image->height/10)continue;
                unsigned first=last+2*i+1;
                if(!(bytes[first]|bytes[first+2]|bytes[cell-1]|bytes[cell+1]))continue;
                auto& q=map.emplace_back();
                q.image=image;
                for(unsigned k=0;k<4;++k){
                    unsigned x=i+(k&1),y=row-1+(k>>1);
                    unsigned a=bytes[(k<2?last:line)+2*x+1];
                    // Eight rotations/reflections in the map header, in strip order.
                    unsigned slot=(k>>1)+2*(k&1);
                    unsigned corner=slot;
                    if(code&32)corner^=2;
                    if(code&64)corner^=1;
                    if(code&128)corner=(corner>>1)|((corner&1)<<1);
                    q.p[k]={ox+ux*(x+1)+vx*(y+1),oy+uy*(x+1)+vy*(y+1),
                        float(col*10)+.5f+9.f*((corner>>1)&1),float(tile*10)+.5f+9.f*(corner&1),
                        0x00808080u|(a<<24)};
                }
            }
        }
    }
};
inline Source source;
}
