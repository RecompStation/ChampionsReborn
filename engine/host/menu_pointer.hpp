#pragma once
#include "ps2/rta_pointer.hpp"
#include <SDL.h>
#include "champions/assets.hpp"
#include "ps2/disc.hpp"
#include <cstring>

namespace host {
// OS cursor so the tip follows input independently of the renderer and
// emulation frame rate, including while the game is loading a menu.
class MenuPointer {
    using Action=ps2::pointer::Action;
    ps2::pointer::Menu menu;
    ps2::pointer::Navigation nav;
    Action command=Action::none;
    using Screen=ps2::pointer::Screen;
    ps2::pointer::Point goal;
    bool choose=false;
    Uint32 aimedAt=0;
    SDL_Cursor *cursor=nullptr;
    unsigned swallowed=0;
    int scale=0;
    bool visible=false;

    champions::assets::Texture art;

    void create(int size){
        scale=size;
        if(art.rgba.empty())return;
        // PAL stores the same artwork in 27x38 non-square texels. Both
        // editions occupy a 34x34 slot in the inventory's logical space.
        int side=16*size;
        auto src=SDL_CreateRGBSurfaceWithFormatFrom(art.rgba.data(),art.width,art.height,
                                                    32,art.width*4,SDL_PIXELFORMAT_RGBA32);
        if(!src)return;
        auto dest=SDL_CreateRGBSurfaceWithFormat(0,side,side,32,SDL_PIXELFORMAT_RGBA32);
        SDL_Cursor *next=nullptr;
        if(dest && SDL_SoftStretchLinear(src,nullptr,dest,nullptr)==0){
            int tip=side/34;
            next=SDL_CreateColorCursor(dest,tip,tip);
        }
        SDL_FreeSurface(dest);
        SDL_FreeSurface(src);
        if(next){
            SDL_SetCursor(next);
            if(cursor)SDL_FreeCursor(cursor);
            cursor=next;
        }
    }
public:
    // Read once at window startup, before the emulation thread starts.
    // The directory and cursor name fit in one sector in both releases.
    bool loadInventoryCursor(){
        using namespace ps2::disc;
        using champions::assets::word;
        auto entry=find("BG/DATA/INVENTRY.LMP");
        std::array<std::uint8_t,kSector> header{};
        if(!entry || entry->size<kSector || !read(entry->sector,1,header.data()))return false;
        unsigned count=word(header,0);
        if(count>(header.size()-4)/12)return false;
        constexpr char name[]="mousecursor.tex";
        for(unsigned i=0;i<count;++i){
            unsigned key=word(header,4+12*i);
            if(key>header.size()-sizeof(name) || std::memcmp(header.data()+key,name,sizeof(name)))continue;
            unsigned offset=word(header,8+12*i), length=word(header,12+12*i);
            if(offset>entry->size || length>entry->size-offset || length<32 || length>8192)return false;
            unsigned skip=offset%kSector, sectors=(skip+length+kSector-1)/kSector;
            std::vector<std::uint8_t> bytes(sectors*kSector);
            if(!read(entry->sector+offset/kSector,sectors,bytes.data()))return false;
            champions::assets::Texture decoded;
            try{
                decoded.load(champions::assets::Bytes(bytes).subspan(skip,length));
            }catch(const std::runtime_error&){return false;}
            art=std::move(decoded);
            return true;
        }
        return false;
    }
    bool active=false;
    void update(bool enabled,std::uint64_t frame){
        auto next=ps2::pointer::snapshot();
        if(menu.screen!=next.screen || menu.table!=next.table || menu.page!=next.page)
            cancel();
        menu=next;
        active=enabled && menu.live(frame);
        if(!active)cancel();
    }
    void cancel(){
        if(nav.target>=0)ps2::pointer::clearHover();
        nav={};command=Action::none;
        if(goal.x>=0)ps2::pointer::aim(0,{});
        goal={};choose=false;
    }
    void show(SDL_Window *window,bool keyboard){
        bool want=active && menu.screen!=Screen::inventory && keyboard && (SDL_GetWindowFlags(window)&SDL_WINDOW_MOUSE_FOCUS);
        if(want){
            int h=0;
            SDL_GetWindowSize(window,nullptr,&h);
            int size=std::clamp((h+270)/540,2,5);
            if(size!=scale)create(size);
        }
        if(visible!=want)SDL_ShowCursor(want?SDL_ENABLE:SDL_DISABLE);
        visible=want;
    }
    void close(){
        if(cursor){SDL_SetCursor(SDL_GetDefaultCursor());SDL_FreeCursor(cursor);cursor=nullptr;}
    }
    bool event(SDL_Window *window,const SDL_Event& e,float aspect){
        if(e.type==SDL_MOUSEBUTTONUP && e.button.button<=3)
            swallowed&=~SDL_BUTTON(e.button.button);
        if(!active)return false;
        if(e.type==SDL_MOUSEWHEEL && (e.wheel.y || e.wheel.x)){
            if(e.wheel.x || (SDL_GetModState()&KMOD_SHIFT))
                command=(e.wheel.x?e.wheel.x:e.wheel.y)>0?Action::right:Action::left;
            else command=e.wheel.y>0?Action::up:Action::down;
            return true;
        }
        bool press=e.type==SDL_MOUSEBUTTONDOWN && e.button.button<=3;
        if(!press && !(e.type==SDL_MOUSEMOTION && (e.motion.xrel || e.motion.yrel)))return false;
        int x,y,w,h;
        SDL_GetMouseState(&x,&y);
        SDL_GetWindowSize(window,&w,&h);
        int index=menu.hit(x,y,w,h,aspect);
        if(press)swallowed|=SDL_BUTTON(e.button.button);
        if(press && e.button.button!=SDL_BUTTON_LEFT)command=Action::back;
        else if(menu.screen==Screen::inventory){
            auto p=ps2::pointer::position(x,y,w,h,aspect);
            if(p.x<0){cancel();return true;}
            if(choose)return true;
            aimedAt=SDL_GetTicks();
            bool inside=p.x>=menu.left && p.x<menu.left+320 && p.y<428;
            goal={std::clamp(p.x,menu.left,menu.left+319),std::min(p.y,427)};
            choose=press && inside;
            if(!menu.network)ps2::pointer::aim(menu.table,goal);
        }else if(menu.screen==Screen::question){
            auto p=ps2::pointer::position(x,y,w,h,aspect);
            if(press && p.y>=315 && p.y<345 && p.x>=220 && p.x<420)
                command=p.x<320?Action::accept:Action::back;
        }else nav.point(menu,index,press);
        return true;
    }
    unsigned mask(unsigned buttons){
        swallowed&=buttons;
        return buttons & ~(active ? unsigned(SDL_BUTTON_LMASK|SDL_BUTTON_RMASK|SDL_BUTTON_MMASK) : swallowed);
    }
    Action sample(std::uint64_t frame,std::uint8_t& lx,std::uint8_t& ly){
        if(menu.screen==Screen::inventory && goal.x>=0){
            // Never confirm a stale click if a panel clamps the cursor or
            // a synchronized game cannot reach the destination in time.
            if(command!=Action::none || SDL_GetTicks()-aimedAt>750){
                ps2::pointer::aim(0,{});
                goal={};choose=false;
            }else{
                int dx=goal.x-menu.tip.x,dy=goal.y-menu.tip.y;
                int tolerance=menu.network?4:1;
                if(std::abs(dx)<=tolerance && std::abs(dy)<=tolerance){
                    if(choose){
                        ps2::pointer::inventoryClick(menu.table,frame);
                        command=Action::accept;
                    }
                    goal={};choose=false;
                }else if(menu.network){
                    // Only send ordinary stick input in synchronized games.
                    auto axis=[](int d){return std::clamp(128+d*5,0,255);};
                    lx=axis(dx);ly=axis(dy);
                }
            }
        }
        auto action=nav.tick(menu,frame,command);
        command=Action::none;
        return action;
    }
};
}
