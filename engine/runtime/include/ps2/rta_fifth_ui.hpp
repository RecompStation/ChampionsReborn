#pragma once
#include "ps2/rta_comfort.hpp"
#include "ps2/rta_fifth.hpp"
#include "ps2/rta_five.hpp"
#include "ps2/rta_room.hpp"
#include "ps2/rta_type_atlas.hpp"
#include "ps2/rta_ui.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace ps2::fifth {
inline bool hudFrame(const champions::display::Widget& q,unsigned w,unsigned h){
    return q.image && !q.label && q.layer==6 && q.y<-.74f*h &&
           std::abs(q.X-q.x-.5f*w)<5 && std::abs(q.Y-q.y-.20536f*h)<4;
}
inline unsigned hudPanel(const champions::display::Widget& q,unsigned w){
    return std::clamp(int((.5f*(q.x+q.X)+w)*2.f/w),0,3);
}
inline void hudLabel(ui::List& layer,unsigned w,unsigned h,const champions::display::Widget& base,
                     float offset,float y,float size,float width,unsigned color,std::string_view s){
    auto& sprites=layer.sprites;
    float sx=w/640.f,sy=h/224.f;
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
}

// Use the original HUD frames to follow local co-op and disappear with
// the HUD in menus and dialogue. Take copies before adding text widgets.
inline void drawCapacity(ui::List& layer,unsigned w,unsigned h,bool (*read)(unsigned,float&,float&)){
    if(!comfort::weightWarning || !w || !h)return;
    champions::display::Widget frames[4]{};
    for(auto& q:layer.sprites)if(hudFrame(q,w,h))frames[hudPanel(q,w)]=q;
    for(unsigned i=0;i<4;++i){
        auto& frame=frames[i];
        float used,limit;
        if(!frame.image || !read(i,used,limit) || !std::isfinite(used) || !std::isfinite(limit) ||
           limit<=0 || used<.9f*limit)continue;
        frame.progressive();
        char text[48];
        std::snprintf(text,sizeof(text),"Weight %.4g / %.4g",used,limit);
        // Keep the label below the original fills during expanded HUD replacement.
        if(room::five::active)frame.x=-float(w);
        hudLabel(layer,w,h,frame,room::five::active?131.f:160.f,60,14,246,
                 used>=limit?0x80394bff:0x8036c9ff,text);
    }
}

// Fit glyph bounds including outlines and descenders into the space above
// the plate. Stock glyph baselines vary by disc and font.
template<class Match>
inline float hudRow(ui::List& layer,unsigned h,float plateTop,bool second,Match match,
                    float center,float& split,bool nativeName=false){
    float lo=0,hi=-float(h),left=0,right=0;
    bool found=false;
    for(auto& q:layer.sprites)if(match(q)){
        lo=std::min(lo,q.y);hi=std::max(hi,q.Y);
        left=found?std::min(left,q.x):q.x;
        right=found?std::max(right,q.X):q.X;
        found=true;
    }
    if(hi<=lo)return center;
    const float sy=h/224.f;
    if(nativeName){
        center=(left+right)*.5f;
        if(second){
            // Keep the original name exactly where the game placed it.
            split=lo;
            return center;
        }
    }
    const float start=second?split:4.f*sy-h;
    const float end=second?plateTop-.5f*sy:split-sy;
    const float scale=std::min(1.f,(end-start)/(hi-lo));
    if(scale<=0)return center;
    const float origin=end-(hi-lo)*scale;
    const float dx=center-(left+right)*.5f;
    for(auto& q:layer.sprites)if(match(q)){
        q.x+=dx;q.X+=dx;
        q.y=origin+(q.y-lo)*scale;q.Y=origin+(q.Y-lo)*scale;
        q.top=0;
    }
    return center;
}

// The local hero is always shown on the left, including a fifth or later
// player with a projected HUD. Never consume a toast while the HUD is hidden.
template<class Title,class Notice>
inline void drawAchievements(ui::List& layer,unsigned w,unsigned h,Title title,Notice notice,bool below=false){
    if(!w || !h)return;
    auto& sprites=layer.sprites;
    auto panel=std::find_if(sprites.begin(),sprites.end(),[=](const auto& q){
        return hudFrame(q,w,h) && !hudPanel(q,w);
    });
    if(panel==sprites.end())return;
    auto plate=*panel;
    plate.progressive();
    const auto first=sprites.size();
    constexpr unsigned gold=0x8055cfff;
    if(auto name=title();!name.empty()){
        if(room::five::active)plate.x=-float(w);
        const float top=room::five::active?(plate.y+h)*.82f-h:plate.y;
        // Match the stock name's actual ink bounds, not the wider health plate.
        float center=plate.x+(room::five::active?131.2f:160.f)*w/640.f;
        float split=top-(room::five::active?12.5f:15.f)*h/224.f;
        if(!room::five::active)center=hudRow(layer,h,top,!below,[&](const auto& q){
            float center=(q.x+q.X)*.5f;
            return q.layer==6 && q.label && center>=plate.x && center<plate.X &&
                   q.y<plate.y && q.Y>=plate.y-24*h/224.f;
        },center,split,true);
        hudLabel(layer,w,h,plate,room::five::active?131.f:160.f,0,13,244,gold,name);
        hudRow(layer,h,top,below,[&](const auto& q){return &q>=sprites.data()+first;},center,split);
    }
    if(auto message=notice();!message.empty()){
        const float sx=w/640.f,sy=h/224.f;
        plate.x=0;
        plate.y=101*sy-h;
        hudLabel(layer,w,h,plate,0,15,17,506,gold,message);
        // A narrow gold rule and translucent backing stay clear of the
        // local title, other players' bars and chat at the bottom.
        auto strip=[&](float top,float bottom,unsigned color){
            sprites.push_back({ui::white(),color,-266*sx,plate.y+top*sy,0,0,
                               266*sx,plate.y+bottom*sy,1,1,0,0,2*w,2*h,7,false,false,true});
        };
        strip(-6,-5,0x603b91bf);
        strip(-5,22,0x68130e09);
    }
    for(auto i=first;i<sprites.size();++i)sprites[i].layer=7;
}

// Snapshot everything on the EE thread. The display thread gets ordinary
// widgets and never reads the mutable simulation state.
inline void drawParty(ui::List& layer,unsigned w,unsigned h,int titleRow=-1){
    using champions::display::Widget;
    auto& sprites=layer.sprites;
    if(!w || !h || !room::five::active)return;
    // Online HUD order swaps the local character into the first position.
    // Keep that order without changing the room identities used for colours.
    // Never draw over a cutscene, menu, or unfinished HUD batch.
    auto isFrame=[=](const Widget& q){return hudFrame(q,w,h);};
    Widget plate{},remotePlate{},hp{},mp{},xp{};
    for(auto& q:sprites)if(isFrame(q)){
        unsigned i=hudPanel(q,w);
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
    const auto& colors=room::seatColors;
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
        // Preserve name legibility as more teammates join. The width
        // limit still keeps long names inside the scaled panel.
        const auto nameStart=sprites.size();
        hudLabel(layer,w,h,base,160,0,17*std::max(1.f,.76f/scale),290,colors[i],name);
        const auto nameEnd=sprites.size();
        if(level){
            // Keep digits readable in the smallest badges at eight seats.
            const float digits=std::max(1.f,.68f/scale);
            hudLabel(layer,w,h,base,276,22+7*digits,16*digits,44,0x80506a71,std::to_string(level));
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
        float split=top-12.5f*sy;
        if(mine && titleRow==1)hudRow(layer,h,top,false,[&](const auto& q){
            return &q>=sprites.data()+nameStart && &q<sprites.data()+nameEnd;
        },origin+160*sx*scale,split);
    }
    std::reverse(sprites.begin()+first,sprites.end());
}
} // namespace ps2::fifth
