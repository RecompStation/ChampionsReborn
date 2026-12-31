#pragma once
#include "ps2/rta_fifth.hpp"
#include "ps2/rta_fifth_gear.hpp"
#include "ps2/rta_five.hpp"
#include "ps2/rta_room.hpp"
#include "ps2/rta_type_atlas.hpp"
#include "ps2/rta_ui.hpp"
#include <algorithm>
#include <cmath>
#include <string>

namespace ps2::fifth {
// Snapshot everything on the EE thread. The display thread gets ordinary
// widgets and never reads the mutable prototype hero or inventory.
inline void drawParty(ui::List& layer,unsigned w,unsigned h){
    using champions::display::Widget;
    auto& sprites=layer.sprites;
    if(!w || !h || !room::five::active)return;
    // Online HUD order swaps the local character into the first position.
    // Keep that order without changing the room identities used for colours.
    // Never draw over a cutscene, menu, or unfinished HUD batch.
    auto isFrame=[=](const Widget& q){
        return q.image && !q.label && q.layer==6 && q.y<-.74f*h &&
               std::abs(q.X-q.x-.5f*w)<5 && std::abs(q.Y-q.y-.20536f*h)<4;
    };
    Widget plate{},remotePlate{},hp{},mp{},xp{};
    for(auto& q:sprites)if(isFrame(q)){
        int i=std::clamp(int((.5f*(q.x+q.X)+w)*2.f/w),0,3);
        if(!i)plate=q;
        else if(!remotePlate.image || i==1)remotePlate=q;
    }
    // A remote panel can drop out on a single field. One copy of each
    // frame is sufficient. Do not flash back to the stock four-seat HUD.
    if(!plate.image || !remotePlate.image)return;
    // Resolve the alternating field origin before compactDrop expands the
    // texture to both fields. Otherwise the entire panel can bob by one row.
    plate.progressive();
    remotePlate.progressive();
    remotePlate.Y=plate.y+(remotePlate.Y-remotePlate.y);
    remotePlate.y=plate.y;
    // Measure the original fills before replacing the four stock panels.
    float sx=w/640.f,sy=h/224.f;
    auto part=[&](const Widget& q){
        if(q.layer!=6 || !q.image || q.y<plate.y-32*sy || q.Y>plate.Y+4*sy)return false;
        if(q.label || isFrame(q))return true;
        return q.image->width>=96*sx && q.image->width<=104*sx && q.image->height<=12*sy;
    };
    for(auto& q:sprites){
        if(!part(q) || q.label || std::abs(q.x-plate.x-38*sx)>5)continue;
        float dy=(q.y-plate.y)/sy;
        if(std::abs(dy-10)<4)hp=q;
        else if(std::abs(dy-20)<3)xp=q;
        else if(std::abs(dy-26)<4)mp=q;
    }
    std::erase_if(sprites,part);
    const auto first=sprites.size();
    // Seat colours match the original rings, plus turquoise for P5.
    constexpr unsigned colors[]={0x80394bff,0x8030df42,0x8022eaff,0x80ff6040,0x80efe059,0x80bd00df,0x80002eff,0x80eee8ee};
    const unsigned count=room::five::capacity;
    // Anchor the local panel at the left. Share the remaining width
    // between teammates without stretching small parties across the screen.
    constexpr float localScale=.82f;
    const float teamScale=std::min(.74f,(4.f-localScale)/(count-1));
    for(unsigned slot=0;slot<count;++slot){
        const unsigned i=slot==0?room::five::local:slot<=room::five::local?slot-1:slot;
        const bool mine=slot==0;
        // The disc supplies a separate single-track frame for teammates.
        // Assemble in native coordinates so the fills stay aligned.
        auto base=mine?plate:remotePlate;
        const float scale=mine?localScale:teamScale;
        const float left=mine?0.f:localScale+(slot-1)*teamScale;
        const auto start=sprites.size();
        base.X-=base.x;base.x=0;
        base.left=base.top=0;base.right=2*w;base.bottom=2*h;
        sprites.push_back(base);
        const auto& snapshot=room::five::displaySnapshot(i);
        // Native fills are full-size textures cropped by per-seat scissors.
        // Use the owner's current ratio, never another actor's crop bounds.
        auto bar=[&](Widget q,float fraction,float top,unsigned color){
            if(!(fraction>0))return;
            fraction=std::min(fraction,1.f);
            const float x=base.x+38*sx,y=base.y+top*sy,width=200*sx*fraction;
            const float height=8*sy;
            if(!q.image){
                sprites.push_back({ui::white(),color,x,y,0,0,x+width,y+height,1,1,
                                   0,0,2*w,2*h,6,false,false,true});
                return;
            }
            // Fill sprites have independent field offsets and scissors.
            // Reuse their artwork, anchoring each to the panel track.
            q.Y=y+(q.Y-q.y);q.y=y;
            q.x=x;q.X=x+width;q.U=q.u+(q.U-q.u)*fraction;
            q.left=q.top=0;q.right=2*w;q.bottom=2*h;
            sprites.push_back(q);
        };
        if(snapshot.valid()){
            bar(hp,snapshot.hp/snapshot.maxHp,10,0x80102662);
            if(mine && snapshot.maxMana>0)bar(mp,snapshot.mana/snapshot.maxMana,26,0x806e5037);
        }
        if(i==room::five::local && xp.image && xp.X>xp.x)
            bar(xp,std::clamp((float(xp.right)-w-xp.x)/(xp.X-xp.x),0.f,1.f),20,0);
        std::string name;
        for(auto ch:room::lobbyState.heroNames[i]){
            if(!ch)break;
            name+=char(ch);
        }
        if(name.empty())name=room::lobbyNames[i];
        if(name.empty())name="P"+std::to_string(i+1);
        unsigned level=snapshot.action?snapshot.action:room::lobbyState.cards[i][1];
        auto label=[&](float offset,float y,float size,float width,unsigned color,std::string_view s){
            float advance=0;
            auto glyph=[](unsigned char c)->const type::Letter& {
                return type::faces[1][(c>='!' && c<='z'?c:'?')-'!'];
            };
            for(auto c:s)advance+=c==' '?12.f:glyph(c).advance/16.f;
            if(!advance)return;
            float dx=sx*std::min(1.65f*size/48,width/advance),height=sy*size/48;
            float x=base.x+offset*sx-advance*dx*.5f;
            for(auto c:s){
                if(c==' '){x+=12*dx;continue;}
                auto& g=glyph(c);
                float l=x+g.left*dx,t=base.y+y*sy+g.top*height;
                sprites.push_back({type::atlas(),color,l,t,float(g.x),float(g.y),
                                   l+g.w*dx,t+g.h*height,float(g.x+g.w),float(g.y+g.h),
                                   0,0,2*w,2*h,6,true,false,true});
                x+=g.advance*dx/16.f;
            }
        };
        // Preserve name legibility as more teammates join. The width
        // limit still keeps long names inside the scaled panel.
        label(160,0,17*std::max(1.f,.76f/scale),290,colors[i],name);
        if(level){
            // Keep digits readable in the smallest badges at eight seats.
            const float digits=std::max(1.f,.68f/scale);
            label(276,22+7*digits,16*digits,44,0x80506a71,std::to_string(level));
        }
        const float origin=320*sx*left-w;
        const float top=(plate.y+h)*localScale-h;
        for(auto n=start;n<sprites.size();++n){
            auto& q=sprites[n];
            q.x=origin+q.x*scale;q.X=std::min(float(w),origin+q.X*scale);
            q.y=top+(q.y-base.y)*scale;q.Y=top+(q.Y-base.y)*scale;
            // Interleave both fields of packed textures at non-native sizes.
            if(!q.label && !q.linearPanel)q.compactDrop=true;
        }
    }
    std::reverse(sprites.begin()+first,sprites.end());
}
inline void drawUI(ui::List& layer,unsigned w,unsigned h){
    auto& sprites=layer.sprites;
    const auto first=sprites.size();
    // Design coordinates are in the US game's 640 x 448 visible raster.
    auto rect=[&](float x,float y,float width,float height,unsigned color){
        sprites.push_back({ui::white(),color,2*x-w,y-h,0,0,2*(x+width)-w,y+height-h,1,1,
                           0,0,2*w,2*h,7,false,false,true});
    };
    auto text=[&](float x,float baseline,float size,unsigned color,std::string_view s,
                  float limit,bool center=false,bool title=false){
        const auto& face=type::faces[title?0:1];
        auto glyph=[&](unsigned char c)->const type::Letter& {
            return face[(c>='!' && c<='z'?c:'?')-'!'];
        };
        float width=0;
        for(auto c:s)width+=c==' '?12.f:glyph(c).advance/16.f;
        if(!width)return;
        float sy=size/48.f,sx=std::min(.87f*sy,limit/width);
        if(center)x-=width*sx*.5f;
        for(auto c:s){
            if(c==' '){x+=12*sx;continue;}
            auto& g=glyph(c);
            float l=2*(x+g.left*sx)-w,t=baseline+g.top*sy-h;
            sprites.push_back({type::atlas(),color,l,t,float(g.x),float(g.y),
                               l+2*g.w*sx,t+g.h*sy,float(g.x+g.w),float(g.y+g.h),
                               0,0,2*w,2*h,7,true,false,true});
            x+=g.advance*sx/16.f;
        }
    };
    constexpr unsigned gold=0x80385f79,ink=0x80060504,ivory=0x80677880,aqua=0x80777f30;
    auto frame=[&](float x,float y,float width,float height){
        rect(x-1,y-1,width+2,height+2,ink);
        rect(x,y,width,height,gold);
        rect(x+1,y+1,width-2,height-2,0x80182833);
        rect(x+2,y+2,width-4,height-4,0x801a1c13);
    };
    // Below the fourth health/mana pair, clear of all four native seats.
    frame(485,78,130,20);
    text(500,92,14,aqua,"P5",22,true);
    rect(512,81,100,14,ink);
    rect(513,82,98,12,0x80090a1d);
    float fill=98*std::clamp(hero.hp/std::max(1.f,hero.maxHp),0.f,1.f);
    if(fill>0){
        rect(513,82,fill,12,0x800d0c53);
        rect(513,83,fill,7,0x80131170);
        rect(513,83,fill,2,hero.hurt?ivory:0x802a317f);
        text(562,92,12,ivory,std::to_string(int(std::ceil(hero.hp)))+" / "+
             std::to_string(int(hero.maxHp)),94,true);
    }else text(562,92,12,gold,"O  Revive",94,true);
    if(gear.open){
        float footer=169+24.f*gear.count;
        frame(363,106,252,footer+31-106);
        text(489,128,18,gold,"P5 Inventory",232,true,true);
        text(489,147,14,ivory,"Damage "+std::to_string(gear.damage())+
             "      Armor "+std::to_string(gear.armor()),230,true);
        rect(373,153,232,1,gold);
        for(unsigned i=0;i<gear.count;i++){
            const auto& item=gear.items[i];
            float y=158+24.f*i;
            if(i==gear.cursor){
                rect(369,y,240,22,gold);
                rect(370,y+1,238,20,0x80232f37);
            }
            text(375,y+15,14,ivory,item.name,119);
            text(521,y+15,12,gold,item.damage?"Damage "+std::to_string(item.damage):
                 "Armor "+std::to_string(item.armor),46,true);
            if(item.equipped)text(575,y+15,12,aqua,"Equipped",56,true);
        }
        rect(373,footer-8,232,1,gold);
        if(gear.cursor<gear.count){
            text(412,footer+11,13,ivory,"I/K  Select",70,true);
            text(489,footer+11,13,ivory,gear.items[gear.cursor].equipped?"U  Remove":"U  Equip",70,true);
        }
        text(566,footer+11,13,ivory,"P  Close",70,true);
    }
    // The native display list walks each layer from back to front.
    std::reverse(sprites.begin()+first,sprites.end());
}
} // namespace ps2::fifth
