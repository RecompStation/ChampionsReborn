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
    std::array<Bytes,440> icons{};
    // Use the disc's own interlaced holder transfer and page palette. Invert
    // Texture::load's 8-bit tile addressing to isolate the medallion.
    static Bytes crop(lmp::Bytes holder,const Texture& page,const Texture& border,int cx,int cy,bool emblem,const art::Entry* image=nullptr,bool badge=false){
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
        // Sample the top ornament and rank socket from an unconnected
        // root, and the bottom ornament from a leaf. These are the only
        // edges free of baked pipe ends. Keep the source skill's centre.
        const int left=pal?27:34,top=pal?54:48;
        const int bx=pal?34:42,root=pal?58:51,leaf=pal?682:597;
        auto sample=[](const Texture& sheet,int x,int y){
            unsigned line=y/2+(y%2)*(sheet.height/2);
            return sheet.rgba[line*sheet.width+x];
        };
        for(int row=-top;row<ry;row++){
            for(int col=-left;col<(pal?41:51);col++){
                float u=(col+.5f)/rx,t=(row+.5f)/ry;
                float radius=u*u+1.53f*t*t;
                if(emblem && radius>1.f && std::abs(u)>.28f)continue;
                auto p=radius<.72f ? sample(page,cx+col,cy+row)
                    : sample(border,bx+col,(row<0?root:leaf)+row);
                if(image && radius<(badge?.765f:.72f)){
                    // Class portraits include a transparent circular edge. Bleed the
                    // opaque interior under the bezel, including its lower seam.
                    unsigned x=unsigned((.5f+u*(badge?.51f:.58f))*image->w);
                    unsigned y=unsigned((.5f+t*(badge?.63f:.72f))*image->h);
                    // The donor skill has translucent cutouts inside the rim.
                    // Composite the portrait on a solid backing, never on the
                    // donor's alpha. Keep the original bezel outside the mask.
                    if(badge)p={35,27,17,255};
                    auto pixel=image->pixels[y*image->w+x];
                    for(unsigned k=0;k<3;k++)p[k]=(pixel[k]*pixel[3]+p[k]*(255-pixel[3]))/255;
                }
                if(!p[3])continue;
                unsigned rgb=p[0]|p[1]<<8|p[2]<<16|unsigned(p[3])<<24;
                auto [it,fresh]=palette.try_emplace(rgb,unsigned(palette.size()+1));
                unsigned i=it->second;
                if(fresh && i>255){
                    // Two disc palettes share one indexed sprite. Reuse
                    // the closest colour if the combined palette is full.
                    unsigned best=~0u;
                    for(auto [key,index]:palette){
                        if(index>255)continue;
                        // A close RGB match from the soft outer rim must not
                        // reintroduce transparency into an opaque portrait.
                        unsigned error=badge && p[3]==255 && (key>>24)!=255 ? 1u<<20 : 0;
                        for(int k=0;k<4;k++){
                            int d=int((key>>(k*8))&255)-int(p[k]);
                            error+=d*d;
                        }
                        if(error<best || (error==best && index<i)){best=error;i=index;}
                    }
                    it->second=i;
                }else if(fresh){
                    unsigned a=224+4*((i&~24u)|((i&8)<<1)|((i&16)>>1));
                    for(unsigned k=0;k<3;k++)out[a+k]=emblem?p[k]:(p[k]+1)/2;
                    out[a+3]=(unsigned(p[3])+1)/2;
                }
                unsigned x=col+left,line=row+top;
                unsigned y=emblem?line:line/2+(line%2)*(pal?52:46);
                unsigned lane=Texture::column(x^(((y>>1 ^ y>>2)&1)*4),y);
                unsigned at=offsets[y/64*2048+Texture::block(x/16,y/16)*64+((y/4)&3)*16+lane];
                if(at)out[at+((x&8)>>2)+((y&2)>>1)]=i;
            }
        }
        return out;
    }
    // The HUD reads the disc's compact 4-bit sprite format. Keep its transfer
    // layout and rebuild the palette and pixels in private slot storage.
    static Bytes quick(unsigned src,const art::Entry& image){
        if(!src || src>0x2000000-1152 || ld32(src+176)!=8 || ld32(src+180)!=2 || ld32(src+320)!=32)return {};
        const unsigned w=ld16(src),h=ld16(src+2),bytes=128+ld16(src+6)*16;
        if(!((w==32 && h==32 && bytes==1024 && ld32(src+324)==32) ||
             (w==25 && h==36 && bytes==1152 && ld32(src+324)==40)))return {};
        Bytes out(g_ram+src,g_ram+src+bytes);
        std::fill_n(out.begin()+224,64,0);
        std::fill_n(out.begin()+368,16*ld32(src+324),0);
        std::array<art::Pixel,1280> grid{};
        for(unsigned i=0;i<grid.size();++i){
            float x=(2.f*(i%32)+1)/w-1,y=(2.f*(i/32)+1)/h-1;
            if(x*x+y*y>1)continue;
            grid[i]=image.pixels[((2*(i/32)+1)*image.h/(2*h))*image.w+(2*(i%32)+1)*image.w/(2*w)];
        }
        // Choose the next colour furthest from the existing palette.
        std::array<unsigned,1280> error{},index{};
        for(unsigned n=0;n<=15;++n){
            size_t best=std::max_element(error.begin(),error.end())-error.begin();
            art::Pixel p=n?grid[best]:art::Pixel{};
            for(unsigned k=0;k<4;k++)out[224+n*4+k]=k==3?(p[k]+1)/2:p[k];
            for(unsigned i=0;i<grid.size();++i){
                unsigned e=0;
                for(unsigned k=0;k<4;k++){
                    int v=int(grid[i][k])-p[k];
                    e+=v*v*(k==3?3:1);
                }
                if(!n || e<error[i]){index[i]=n;error[i]=e;}
            }
        }
        // Wheel widgets draw even scanlines followed by odd scanlines.
        for(unsigned i=0;i<32*h;i++){
            unsigned y=i/32,line=y/2+(y%2)*(h/2);
            out[368+line*16+(i%32)/2]|=index[i]<<((i%2)*4);
        }
        return out;
    }
    explicit TreeArt(bool emblem=false){
        lmp::Archive archive("inventry");
        auto holder=archive.get("spellholdmid.tex");
        if(holder.size()!=(rta_layout::pal?9840:10384))return;
        Texture border;
        border.load(archive.get("skilltreebarbarian.tex"));
        if(border.width<100 || border.height<(rta_layout::pal?732u:640u))return;
        constexpr const char* names[]={"barbarian","cleric","shadowknight","ranger","wizard","berserker","shaman"};
        for(unsigned j=0;j<7;j++){
            Texture page;
            try{page.load(archive.get(std::string("skilltree")+names[j]+".tex"));}
            catch(const std::runtime_error&){continue;}
            for(unsigned i=0;i<nativeCount[j];i++){
                unsigned node=original(j)+40*i,id=ld32(node+8);
                if(!id)continue;
                unsigned x=ld32(node+32),y=ld32(node+36);
                if(x>320 || y>900)continue;
                int cx=int(x)+25,cy=int(y)+27;
                if(rta_layout::pal){cx=(cx*4+2)/5;cy=(cy*8+3)/7;}
                auto &frame=icons[300+j*20+i];
                frame=crop(holder,page,border,cx,cy,emblem);
                if(ld8(node)==1 && id<102 && icons[id].empty())icons[id]=frame;
            }
        }
    }
};
inline unsigned treeTexture(unsigned id,bool emblem=false,const art::Entry* image=nullptr,unsigned wheel=0,bool badge=false){
    auto skill=registry().find(id);
    unsigned glyph=!skill?id:skill->icon?skill->icon:
        (skill->attribute() || skill->type==10)?51:skill->donor();
    // The menu sprite uses linear scanlines, unlike the inventory holder.
    static const TreeArt inventory,menu(true);
    const auto& art=emblem?menu:inventory;
    if(!image && skill)image=ps2::art::get(skill->id,"icon",0);
    static std::map<unsigned,TreeArt::Bytes> custom;
    unsigned sprite=image?1024+image->id*4+(badge?3u:wheel?2u:unsigned(emblem)):0;
    if(image && !custom.contains(sprite)){
        lmp::Archive archive("inventry");
        auto holder=archive.get("spellholdmid.tex");
        TreeArt::Texture border;
        border.load(archive.get("skilltreebarbarian.tex"));
        if(holder.size()!=(rta_layout::pal?9840:10384) || border.width<100 || border.height<(rta_layout::pal?732u:640u))return 0;
        custom[sprite]=wheel?TreeArt::quick(wheel,*image):TreeArt::crop(holder,border,border,42,60,emblem,image,badge);
    }
    if(!image && (glyph>=art.icons.size() || art.icons[glyph].empty()))return 0;
    // Keep active inventory draws resident until their list has been consumed.
    constexpr unsigned start=0x10000,stride=0x2900,count=(bank-start)/stride;
    struct Slot {unsigned glyph;std::uint64_t tick;};
    static_assert(stride>=10384);
    static Slot slots[count]{};
    unsigned key=image?sprite:glyph+(emblem?512:0);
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
    auto& bytes=image?custom[sprite]:art.icons[glyph];
    if(bytes.empty())return 0;
    std::memcpy(g_ram+dst,bytes.data(),bytes.size());
    st32(dst+16,dst+128);
    st32(dst+28,~0u);
    slots[best]={key,now};
    return dst;
}
// Disc pipes for unmodified layouts are drawn by the original menu. Its
// junctions are baked for individual classes, so rerouted connections use
// the cross-section of the straight pipe from the same regional archive.
inline bool stockPipes(unsigned job){
    if(job>=classEnd)return false;
    auto &r=registry();
    auto &b=r.branches[job];
    if(!b.size)return true;
    unsigned donor=r.base(job);
    if(b.size<nativeCount[donor])return false;
    for(unsigned i=0;i<b.size;++i){
        auto &n=b.nodes[i];
        if(i>=nativeCount[donor]){
            if(n.parent)return false;
            continue;
        }
        unsigned src=original(donor)+40*i;
        if(n.source!=i || n.x!=ld32(src+32) || n.y!=ld32(src+36) || !n.prerequisites.empty())return false;
        unsigned id=n.parent?0:~0u;
        if(n.parent>=2){
            if(n.parent-2>=nativeCount[donor])return false;
            id=ld32(original(donor)+40*(n.parent-2)+8);
        }
        if(ld32(src+24)!=id)return false;
    }
    return true;
}

// A rearranged sheet needs the frame at the original source position,
// including passive symbols that share IDs with spells. Reserve texture
// slots only for rows visible through the scrolling inventory window.
inline unsigned nodeIcon(unsigned base,unsigned index,unsigned kind,unsigned id,int scroll){
    unsigned job=pageJob(base);
    if(job!=7 && index<registry().branches[job].size){
        const auto &node=registry().branches[job].nodes[index];
        int y=int(node.y)+185-scroll;
        if(y<55 || y>555)return 0;
        if(!stockPipes(job)){
            if(node.source<firstCustom)return 300+20*registry().base(job)+node.source;
            if(node.source>=donorStart)return 300+node.source-donorStart;
        }
    }
    return kind && registry().find(id)?id:0;
}

template<class Fill>
inline void paintTreeLinks(const Branch& b,unsigned base,unsigned seat,unsigned donor,
                           int ox,int oy,const std::array<unsigned,5>& palette,Fill fill){
    // Composite the paths in tree coordinates before sending any draws.
    // Shared stems, corners and T junctions then have a single continuous
    // highlight. Layer 3 is behind the original frame and number draws.
    constexpr int width=320,top=143,bottom=448;
    std::array<unsigned char,width*(bottom-top)> pixels{};
    auto segment=[&](bool horizontal,int fixed,int lo,int hi,bool lit){
        if(lo>hi)std::swap(lo,hi);
        int x0=(horizontal?lo:fixed)-ox+25,x1=(horizontal?hi:fixed)-ox+25;
        int y0=horizontal?fixed:lo,y1=horizontal?fixed:hi;
        for(int y=std::max(top,y0-2);y<=std::min(bottom-1,y1+2);++y)
            for(int x=std::max(0,x0-2);x<=std::min(width-1,x1+2);++x){
                int dx=std::max({0,x0-x,x-x1}),dy=std::max({0,y0-y,y-y1});
                if(dx*dx+dy*dy>5)continue;
                auto &v=pixels[(y-top)*width+x];
                unsigned char shade=(lit?6:3)-std::max(dx,dy);
                v=std::max(v,shade);
            }
    };
    for(unsigned pass=0;pass<2;++pass)for(unsigned j=0;j<b.size;++j){
        auto &p=b.nodes[j];
        if(hasParent(seat,donor,p.source)!=bool(pass))continue;
        for(unsigned i=0;i<b.size;++i){
            auto &n=b.nodes[i];
            if(!n.parent || !n.connects(p.source,ld32(base+j*40+8)))continue;
            int x=ox+int(p.x),X=ox+int(n.x),y=oy+int(p.y),Y=oy+int(n.y);
            if(x==X){
                segment(false,x,y,Y,pass);
                continue;
            }
            // All branches crossing the same row gap use its shared
            // centre, including long links that pass an intervening row.
            int mid=y+(Y-y)/2;
            for(unsigned k=0;k<b.size;++k){
                int row=oy+int(b.nodes[k].y);
                if(row>y && row<Y && std::abs(mid-row)<46){
                    int prev=y;
                    for(unsigned m=0;m<b.size;++m){
                        int other=oy+int(b.nodes[m].y);
                        if(other<row)prev=std::max(prev,other);
                    }
                    mid=prev+(row-prev)/2;
                    break;
                }
            }
            // The rank rim extends 48 units above the lower centre, while
            // the upper finial ends 40 units below its centre.
            mid-=4;
            segment(false,x,y,mid,pass);
            segment(true,mid,x,X,pass);
            segment(false,X,mid,Y,pass);
        }
    }
    // Coalesce solid rectangles so long vertical runs cost one draw per
    // stripe, regardless of the scroll offset or distance between rows.
    for(int y=0;y<bottom-top;y++)for(int x=0;x<width;){
        auto pos=y*width+x;
        auto shade=pixels[pos];
        if(!shade){++x;continue;}
        int end=x+1;
        while(end<width && pixels[y*width+end]==shade)++end;
        int stop=y+1;
        for(;stop<bottom-top;stop++){
            auto row=pixels.begin()+stop*width;
            if(!std::all_of(row+x,row+end,[shade](auto v){return v==shade;}))break;
            std::fill(row+x,row+end,0);
        }
        unsigned color=palette[(shade-1)%3];
        if(shade<=3)color=(color&0xfefefe)>>1;
        fill(ox-25+x,top+y,ox-25+end,top+stop,color|0x80000000u);
        x=end;
    }
}

template<class Fill>
inline void drawPipes(unsigned base,unsigned seat,int ox,int oy,Fill fill){
    unsigned job=pageJob(base);
    if(seat>=4 || job==7 || stockPipes(job))return;
    const auto &b=registry().branches[job];
    static const auto palette=[](){
        std::array<unsigned,5> colors={0x131710,0x31473d,0x526b60,0x384e40,0x141912};
        try{
            lmp::Archive archive("inventry");
            champions::assets::Texture pipe;
            pipe.load(archive.get("pipe4.tex"));
            if(pipe.width>=4 && pipe.height>=8)for(unsigned k=0;k<5;++k){
                auto pixel=pipe.rgba[(pipe.height/4)*pipe.width+k*(pipe.width-1)/4];
                if(pixel[3])colors[k]=pixel[0]|pixel[1]<<8|pixel[2]<<16;
            }
        }catch(const std::runtime_error&){}
        return colors;
    }();
    paintTreeLinks(b,base,seat,registry().base(job),ox,oy,palette,fill);
}

}
