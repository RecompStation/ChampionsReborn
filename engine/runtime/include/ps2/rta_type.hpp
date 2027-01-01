#pragma once
#include "ps2/rta_type_atlas.hpp"
#include "ps2/rta_hd_icons.hpp"
#include "ps2/rta_ui.hpp"
#include "ps2/memory.hpp"
#include <atomic>

namespace ps2::type {
using champions::display::Widget;

struct Metric { unsigned short right,bottom,index; short offset; };
struct Sheet {
    std::atomic<bool> ready{};
    std::unordered_map<unsigned,Metric> boxes;
    std::unordered_map<unsigned,Metric> buttons;
    void load(unsigned font){
        if(ready.load())return;
        for(unsigned i=0;i<147;i++){
            unsigned p=font+532+i*16,code=ld16(p);
            auto it=std::lower_bound(std::begin(faces[0]),std::end(faces[0]),code,
                [](const Letter& g,unsigned c){return g.code<c;});
            int slot=prompts::iconSlot(code);
            if(slot<0 && (it==std::end(faces[0]) || it->code!=code))continue;
            unsigned l=ld16(p+2),r=ld16(p+4),t=ld16(p+6),b=ld16(p+8);
            if(l>=r || r>256 || t>=b || b>ld16(font+2894))continue;
            if(slot>=0){
                buttons.emplace(l+256u*t,Metric{std::uint16_t(r),std::uint16_t(b),std::uint16_t(slot),0});
                continue;
            }
            boxes.emplace(l+256u*t,Metric{std::uint16_t(r),std::uint16_t(b),
                          std::uint16_t(it-faces[0]),std::int16_t(ld16(p+10))});
        }
        ready.store(true);
    }
};
// One immutable table per edition and size, published from the EE thread.
inline Sheet* sheetFor(unsigned rows){
    static Sheet pages[4];
    switch(rows){
        case 65:return pages;
        case 66:return pages+1;
        case 86:return pages+2;
        case 89:return pages+3;
        default:return nullptr;
    }
}
struct Slot {
    unsigned index;
    float origin,gap;
};
inline constexpr float hdScale=.92f;
inline constexpr float bodySize=15.f;
inline constexpr float spaceAdvance=14.f;
inline constexpr float textAspect(bool pal){return pal?1.14f:1.65f;}

// Both the white and tinted passes of dialogue must use the same metrics.
inline bool prose(unsigned rgb){
    return rgb==0x808080 || rgb==0x3a5262;
}
inline void layout(std::span<Widget> line,std::span<const Slot> slots,bool medium,bool pal){
    bool compact=line.front().compactDrop;
    bool title=scene::hdHeading(line.front().color,medium,slots.front().origin);
    auto& face=faces[title?0:1];
    float scale=compact?.5f:1.f;
    unsigned rgb=line.front().color&0xffffff;
    float start=line.front().x;
    bool centered=std::abs(start+line.back().X)<=4;
    // The level-up pulse passes through the table tint. Keep corner
    // numbers centered at the normal digit width throughout the pulse.
    float row=slots.front().origin;
    bool table=!compact && !medium && rgb==0x323c3c && !centered;
    if(table && slots.size()<=3 && std::abs(row)>(pal?128.f:112.f) &&
       std::abs((start+line.back().X)*.5f)>(pal?200.f:250.f) &&
       std::all_of(slots.begin(),slots.end(),[&](Slot s){
           auto code=face[s.index].code;
           return code>='0' && code<='9';
       }))table=false;
    // Creation uses two fixed left stops for labels and indented lore.
    bool indent=std::abs(start+(pal?432.f:538.f))<=2;
    bool creation=!medium && !compact && (indent || std::abs(start+(pal?448.f:558.f))<=2) &&
        (rgb==0x316864 || rgb==0x585e5d || rgb==0x325d18 || (rgb>>16)==0x68);
    // The import browser and its confirmation sheet print the labels
    // right-aligned against a tab stop. Values start at the next stop.
    bool importLabel=table && row>0 && std::abs(line.back().X-(pal?210.f:262.f))<=2;
    bool importValue=!medium && row>0 && std::abs(start-(pal?244.f:304.f))<=2 &&
        (table || rgb==0x404092);
    bool sheetLabel=!medium && rgb==0x316864 && std::abs(line.back().X+(pal?260.f:326.f))<=2 &&
        row>=(pal?-110.f:-96.f) && row<0;
    bool sheetValue=!medium && rgb==0x585e5d && std::abs(start+(pal?236.f:296.f))<=2 &&
        row>=(pal?-110.f:-96.f) && row<0;
    // paintLobby uses menu x=74. PAL rounds the measured midpoint
    // and the glyph positions separately, so snap both lines to one edge.
    float seatStart=pal?-394.f:-492.f;
    bool seatLine=!medium && row>0 && (rgb==0x77d794 || rgb==0xcde1ee) &&
        std::abs(start-seatStart)<=4;
    if(seatLine)start=seatStart;
    bool dialogue=medium && prose(rgb) && row>0;
    // The script adds two leading spaces to the opening line. Match the
    // continuation margin in both passes without moving inline text.
    if(dialogue && std::abs(start+(pal?396.f:496.f))<=2)
        start=pal?-424.f:-528.f;
    bool choice=medium && row>0 && std::abs(start+(pal?376.f:468.f))<=12 &&
        (rgb==0x36775a || rgb==0x404040);
    // The audio and brightness sliders share a right-aligned label stop.
    bool slider=medium && (rgb==0x446b6a || rgb==0x1d392c) &&
        std::abs(line.back().X+(pal?36.f:44.f))<=2;
    // Lore lines advance only 14 NTSC pixels, save rows and stats 17,
    // dialogue 19. Leave room below the baseline for Lora's descenders.
    float size=medium?(title?22.f:18.f):bodySize;
    if(dialogue)size=16.f;
    if(creation && indent && rgb==0x585e5d)size=13.f;
    if(!medium && (title || compact))size=18.f;
    float em=size*(pal?1.14f:1.f)*scale*hdScale;
    float baseline=slots.front().origin+scale*(pal?(medium?24:22):(medium?22:20));
    float advance=0;
    for(auto s:slots)advance+=face[s.index].advance/16.f+s.gap;
    float width=line.back().X-line.front().x;
    // Fit each run to its measured bounds so adjacent values, selection
    // arrows, inline prompts and mouse hit regions stay where the game put them.
    float aspect=textAspect(pal);
    if(dialogue || creation || table)aspect*=1.17f;
    float sx=std::min(width/advance,em*aspect/48.f),sy=em/48.f;
    // Centering each wrapped line independently creates a ragged left edge.
    float x=start;
    if(line.front().leftAligned)x=line.front().x;
    else if(slider || importLabel || sheetLabel)x+=width-advance*sx;
    else if(!table && !creation && !dialogue && !choice && !importValue && !sheetValue && !seatLine)
        x+=(width-advance*sx)*.5f;
    for(size_t i=0;i<line.size();++i){
        auto& q=line[i];
        auto& g=face[slots[i].index];
        x+=slots[i].gap*sx;
        q.x=x+g.left*sx;q.X=q.x+g.w*sx;
        q.y=baseline+g.top*sy;q.Y=q.y+g.h*sy;
        q.u=g.x;q.U=g.x+g.w;q.v=g.y;q.V=g.y+g.h;
        q.image=atlas();q.linearPanel=true;
        x+=g.advance*sx/16.f;
    }
}
} // namespace ps2::type

namespace ps2::scene {
bool hdHeading(unsigned color,bool medium,float y){
    // Menu choices (including disabled rows), prompts and prose use
    // mixed case regardless of selection or animated highlight colour.
    if(medium)return false;
    unsigned rgb=color&0xffffff;
    return rgb==0x55cfff || rgb==0x6cec68 || rgb==0x5c5cff ||
           rgb==0x4ba3d6 || (rgb==0x316864 && y<-100);
}
// Measure in the same horizontal widget units used by layout().
float hdBodyWidth(std::string_view text,bool pal){
    using namespace ps2::type;
    float advance=0;
    for(unsigned char c:text){
        if(c==' '){advance+=spaceAdvance;continue;}
        auto& face=faces[1];
        auto it=std::lower_bound(std::begin(face),std::end(face),c,
            [](const Letter& g,unsigned code){return g.code<code;});
        advance+=it!=std::end(face) && it->code==c?it->advance/16.f:48.f;
    }
    return advance*bodySize*(pal?1.14f:1.f)*hdScale*textAspect(pal)/48.f;
}
bool hdFontReady(unsigned rows){
    auto sheet=type::sheetFor(rows);
    return sheet && sheet->ready.load();
}
// Some dialogs and inventory transitions draw through the GS instead of
// the native widget list. Fit both faces to the disc's existing UV cells.
// The unused lower half of the 1024-square page holds the title variant.
void hdFontPage(unsigned rows,std::span<std::uint32_t> page){
    if(page.size()!=1024*1024 || !hdFontReady(rows))return;
    auto& atlas=*type::atlas();
    std::copy_n(page.begin(),4*rows*1024,page.begin()+512*1024);
    bool pal=rows==66 || rows==86,medium=rows>75;
    float em=(medium?18.f:15.f)*(pal?1.14f:1.f)*type::hdScale;
    const auto& icons=*prompts::hd::atlas();
    for(auto& [pos,m]:type::sheetFor(rows)->buttons){
        unsigned x=pos%256*4,y=pos/256*2,w=m.right*4-x,h=m.bottom*2-y;
        for(unsigned j=0;j<h;j++)for(unsigned i=0;i<w;i++){
            // Small GS cells need coverage filtering to retain narrow key strokes.
            unsigned r=0,g=0,b=0,a=0;
            for(unsigned sy=1;sy<8;sy+=2)for(unsigned sx=1;sx<8;sx+=2){
                unsigned u=prompts::hd::left(m.index)+(8*i+sx)*prompts::hd::tile/(8*w);
                unsigned v=prompts::hd::top(m.index)+(8*j+sy)*prompts::hd::tile/(8*h);
                auto p=icons.rgba[v*icons.width+u];
                r+=p[0]*p[3];g+=p[1]*p[3];b+=p[2]*p[3];a+=p[3];
            }
            auto at=(y+j)*1024+x+i;
            page[at]=page[at+512*1024]=a ? (r/a)|((g/a)<<8)|((b/a)<<16)|(((a+16)/32)<<24) : 0;
        }
    }
    for(auto& [pos,m]:type::sheetFor(rows)->boxes){
        unsigned x=pos%256*4,y=pos/256*2,w=m.right*4-x,h=m.bottom*2-y;
        float baseline=2.f*((pal?(medium?24:22):(medium?22:20))-m.offset);
        for(unsigned title=0;title<2;title++){
            auto& g=type::faces[title?0:1][m.index];
            // Respect the original baseline. Filling every cell vertically
            // raises descenders and shrinks letters with ascenders.
            float sy=em/24.f;
            if(g.top<0 && baseline>0)sy=std::min(sy,baseline/-g.top);
            if(g.top+g.h>0 && baseline<h)
                sy=std::min(sy,(h-baseline)/(g.top+g.h));
            if(sy<.45f || baseline<=0 || baseline>=h)sy=float(h)/g.h;
            float top=std::clamp(baseline+g.top*sy,0.f,std::max(0.f,h-g.h*sy));
            for(unsigned j=0;j<h;j++)for(unsigned i=0;i<w;i++){
                auto u=g.x+(2*i+1)*g.w/(2*w);
                int v=int(std::floor((j+.5f-top)/sy));
                auto& dest=page[(title*512+y+j)*1024+x+i];
                if(v<0 || v>=g.h){dest=0;continue;}
                auto p=atlas.rgba[(g.y+v)*atlas.width+u];
                dest=p[0]*0x10101u|((p[3]+1u)/2<<24);
            }
        }
    }
}
void typeset(unsigned texture,std::span<champions::display::Widget> glyphs){
    using namespace ps2::type;
    if(glyphs.empty() || texture<2892 || !valid(texture-2892,2916))return;
    unsigned font=texture-2892,h=glyphs.front().image->height;
    if(ld16(font)!=147 || ld32(font+16)!=texture || ld16(texture)!=256 || ld16(texture+2)!=h ||
       (h!=130 && h!=132 && h!=172 && h!=178))return;
    bool medium=h>150,pal=h==132 || h==172;
    // The EE thread owns both the disc metrics and the pending widget list.
    auto& sheet=*sheetFor(h/2);
    sheet.load(font);
    std::vector<Slot> slots;
    auto flush=[&](size_t end){
        if(!slots.empty())type::layout(glyphs.subspan(end-slots.size(),slots.size()),slots,medium,pal);
        slots.clear();
    };
    for(size_t i=0;i<glyphs.size();++i){
        auto q=glyphs[i];
        if(!q.progressive() || q.u<0 || q.u>=256 || q.X<=q.x){flush(i);continue;}
        unsigned pos=unsigned(q.u)+256*unsigned(q.v);
        auto it=sheet.boxes.find(pos);
        if(it==sheet.boxes.end() || q.U!=it->second.right || q.V!=it->second.bottom){
            flush(i);
            auto button=sheet.buttons.find(pos);
            if(button!=sheet.buttons.end() && q.U==button->second.right && q.V==button->second.bottom){
                unsigned slot=button->second.index;
                q.image=prompts::hd::atlas();
                q.u=prompts::hd::left(slot);q.v=prompts::hd::top(slot);
                q.U=q.u+prompts::hd::tile;q.V=q.v+prompts::hd::tile;
                q.linearPanel=true;
                glyphs[i]=q;
            }
            // Keep stock arrows and full-colour prompts out of the text ink filter.
            glyphs[i].glyphArt=true;
            continue;
        }
        auto m=it->second;
        float scale=q.compactDrop?.5f:1.f;
        float origin=q.y-m.offset*scale,gap=0;
        if(!slots.empty()){
            auto& prev=glyphs[i-1];
            float dx=(q.x-prev.X)/scale;
            // Only the key grid has individual character centers. A pause
            // menu fade crosses the same blue value for one frame.
            unsigned rgb=q.color&0xffffff;
            bool key=medium && origin<0 && q.X<-80 &&
                (rgb==0x585e5d || (q.color>>16)==0x5f68);
            // Preserve the native tab after a save slot number, even when
            // a wider digit makes the gap look like a regular word space.
            auto last=faces[1][slots.back().index].code;
            bool slotTab=rgb==0x323c3c && dx>2 && (slots.size()==2 || slots.size()==3) &&
                last=='.' &&
                std::all_of(slots.begin(),slots.end()-1,[](Slot s){
                    auto c=faces[1][s.index].code;
                    return c>='0' && c<='9';
                });
            // Hints sometimes put two eight-pixel spaces after a sentence.
            // Splitting there centres the two halves independently. Keep
            // the native slot tab above and wider column gaps separate.
            bool sentence=slots.size()>1 && (last=='.' || last=='!' || last=='?');
            float maxGap=(sentence || (medium && prose(rgb) && origin>0))?34.f:20.f;
            // PAL advances overlap the adjacent glyph cell by one native
            // pixel (two horizontal units). Keep these letters together.
            // A two-digit slot can end within a space of its location. Never
            // typeset separate columns as a single centered string.
            if(key || slotTab || prev.leftAligned!=q.leftAligned ||
               std::abs(origin-slots.front().origin)>.6f || prev.color!=q.color ||
               prev.compactDrop!=q.compactDrop || dx<(pal?-2.f:-1.f) ||
               dx>maxGap ||
               q.left!=prev.left || q.right!=prev.right || q.top!=prev.top || q.bottom!=prev.bottom)
                flush(i);
            else if(dx>2)gap=spaceAdvance;
        }
        slots.push_back({m.index,origin,gap});
    }
    flush(glyphs.size());
}
}
