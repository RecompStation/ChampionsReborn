#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>

namespace ps2::pointer {
// Copy just the menu geometry across the emulation/window thread boundary.
// The host never reads guest memory or changes synchronized game state.
struct Point { int x=-1,y=-1; };
inline Point position(int x,int y,int w,int h,float aspect){
    if(w<=0 || h<=0 || aspect<=0)return {};
    float vw=std::min(float(w),h*aspect), vh=vw/aspect;
    float u=(x-(w-vw)/2)*640/vw, v=(y-(h-vh)/2)*448/vh;
    if(u<0 || v<0 || u>=640 || v>=448)return {};
    return {int(u),int(v)};
}

enum class Screen { list, slots, question, inventory, classes, imports };
struct ClassGrid {
    static constexpr unsigned columns=4, capacity=8;
    static int x(unsigned cell){return 70+60*(cell%columns);}
    static int y(unsigned cell){return 74+54*((cell%capacity)/columns);}
    static unsigned move(unsigned index,unsigned count,unsigned buttons){
        if(!count)return 0;
        if(buttons&0x2000)return (index+1)%count;
        if(buttons&0x8000)return (index+count-1)%count;
        if(buttons&0x5000){
            unsigned rows=(count+columns-1)/columns;
            unsigned next=(index/columns+((buttons&0x1000)?rows-1:1))%rows;
            return std::min(count-1,next*columns+index%columns);
        }
        return index;
    }
};
struct Menu {
    Screen screen=Screen::list;
    int left=0;
    Point tip{};
    bool network=false;
    struct Row { int index, x, y, half; };
    std::array<Row,128> rows{};
    unsigned count=0, table=0, page=0;
    int selected=-1;
    std::uint64_t frame=0;

    void row(unsigned index, int x, int top, int width, unsigned type, unsigned flags) {
        if(index>=rows.size() || count>=rows.size() || type==5 || (flags&1))return;
        // Native text starts three units above its 22-unit selection band.
        rows[count++]={int(index),x,top+3+11,std::clamp(width/2,36,320)};
    }
    // The custom two-panel lobby uses 26-unit rows in the right panel.
    void importRows(unsigned first,unsigned n,unsigned current){
        screen=Screen::imports;
        selected=int(current);
        for(unsigned i=0;i<n && i<13;++i)
            rows[count++]={int(first+i),204,int(110+17*i),96};
    }
    void lobbyRow(unsigned index,int top){
        if(count<rows.size())rows[count++]={int(index),504,top+11,110};
    }
    bool live(std::uint64_t now) const {
        return (count || screen!=Screen::list) && now>=frame && now-frame<=2;
    }
    int hit(int x,int y,int w,int h,float aspect) const {
        auto [u,v]=position(x,y,w,h,aspect);
        if(u<0)return -1;
        if(screen==Screen::slots){
            if(u<66 || u>=574 || v<134 || v>=219)return -1;
            unsigned i=(v-134)/17;
            return i<count?rows[i].index:-1;
        }
        for(unsigned i=0;i<count;++i){
            auto r=rows[i];
            int height=screen==Screen::classes?26:screen==Screen::imports?9:11;
            if(v>=r.y-height && v<r.y+height-(screen==Screen::imports) && u>=r.x-r.half && u<=r.x+r.half)return r.index;
        }
        return -1;
    }
};
inline thread_local Menu drawing;
inline Menu latest;
inline std::mutex guard;
inline void begin(unsigned table,unsigned page){
    drawing.screen=Screen::list;
    drawing.count=0;
    drawing.table=table;
    drawing.page=page;
}
inline void publish(std::uint64_t frame,bool network=false){
    drawing.network=network;
    if(!drawing.count)return;
    drawing.frame=frame;
    std::lock_guard lock(guard);
    latest=drawing;
}
inline Menu snapshot(){
    std::lock_guard lock(guard);
    return latest;
}

// A mouse position identifies a visible row directly. Consume it once on
// the game thread, only while the same local menu is still accepting input.
struct Hover {
    unsigned table=0,page=0;
    Screen screen=Screen::list;
    int index=-1;
    std::uint64_t frame=0;
};
inline Hover hover;
inline void clearHover(){
    std::lock_guard lock(guard);
    hover={};
}
inline void requestHover(const Menu& m,int index){
    std::lock_guard lock(guard);
    hover={};
    if(m.network || index<0)return;
    for(unsigned i=0;i<m.count;i++){
        if(m.rows[i].index==index){
            hover={m.table,m.page,m.screen,index,m.frame};
            break;
        }
    }
}
inline int takeHover(std::uint64_t frame,unsigned table,unsigned page,Screen screen){
    std::lock_guard lock(guard);
    if(hover.index<0 || hover.table!=table || hover.page!=page || hover.screen!=screen)return -1;
    auto h=hover;
    hover={};
    if(latest.network || !latest.live(frame) || frame-h.frame>2 ||
       latest.table!=table || latest.page!=page || latest.screen!=screen)return -1;
    for(unsigned i=0;i<latest.count;i++)
        if(latest.rows[i].index==h.index)return h.index;
    return -1;
}

// The card UI can show five rows at a time. Its empty last row is a
// valid destination only when saving. The prompt has its own input phase.
inline void browser(std::uint64_t frame,unsigned table,unsigned mode,bool choosing,
                    unsigned first,unsigned total,unsigned selected,bool network=false){
    // Mode 9 publishes its own scrolling character list.
    if(mode==9)return;
    Menu m;
    m.network=network;
    m.frame=frame;m.table=table;m.page=mode;
    m.screen=mode==3 && !choosing?Screen::question:Screen::slots;
    if(m.screen==Screen::slots && first<10 && total<=10){
        unsigned end=std::min(10u,total+unsigned(mode==3));
        m.selected=int(selected);
        for(unsigned i=first;i<end && i<first+5;i++)
            m.rows[m.count++].index=int(i);
    }
    std::lock_guard lock(guard);
    latest=m;
}

// Local inventory panels use the game's own cursor. Deliver one movement
// per mouse event, leaving subsequent stick and keyboard motion untouched.
inline std::atomic<unsigned> keyboardSeat{0};
// A simulated Cross from a click and a real Cross share the pad bit.
// Tag the former so a parked pointer cannot override keyboard selection.
inline unsigned clickPanel=0;
inline std::uint64_t clickedAt=0;
inline void inventoryClick(unsigned state,std::uint64_t frame){
    std::lock_guard lock(guard);
    clickPanel=state;clickedAt=frame;
}
inline bool takeInventoryClick(unsigned state,std::uint64_t frame,bool network){
    std::lock_guard lock(guard);
    if(state!=clickPanel)return false;
    clickPanel=0;
    return frame>=clickedAt && frame-clickedAt<=(network?16u:3u);
}
inline Point pending{};
inline unsigned panel=0;
inline void aim(unsigned state,Point p){
    std::lock_guard lock(guard);
    pending=p;panel=state;
}
inline Point inventory(std::uint64_t frame,unsigned state,unsigned owner,int left,
                       Point tip,bool network,unsigned local){
    if(owner!=(network?local:keyboardSeat.load()))return {};
    std::lock_guard lock(guard);
    Point move;
    if(!network && panel==state && latest.screen==Screen::inventory &&
       latest.table==state && latest.live(frame))move=pending;
    panel=0;
    latest.screen=Screen::inventory;
    latest.table=state;latest.page=0;latest.frame=frame;
    latest.left=left;latest.tip=tip;latest.network=network;
    latest.count=0;latest.selected=-1;
    return move;
}

enum class Action { none, up, down, accept, back, left, right };
// Confirm only after the game draws the requested selection. Synchronized
// play still goes through the ordinary pad path for every row change.
struct Navigation {
    unsigned table=0,page=0;
    int target=-1, waiting=-1;
    bool click=false;
    unsigned retries=0;
    Action pulse=Action::none;
    std::uint64_t start=0,release=0;
    void point(const Menu& m,int index,bool confirm){
        if(click && !confirm)return;
        requestHover(m,index);
        if(!m.network && pulse==Action::none)start=m.frame;
        table=m.table; page=m.page; target=index; click=confirm && index>=0;
    }
    Action tick(const Menu& m,std::uint64_t now,Action command=Action::none){
        // Import scrolls to keep the selected row visible. Its indices
        // are absolute, so a confirmed click can span a window change.
        if(m.screen==Screen::imports && table==m.table && target==m.selected)page=m.page;
        if(!m.live(now) || m.table!=table || m.page!=page){
            *this={};
            if(!m.live(now) || command==Action::none)return Action::none;
            point(m,-1,false);
        }
        if(command!=Action::none){
            clearHover();
            target=waiting=-1; click=false;
            pulse=command; start=now;
        }
        if(pulse!=Action::none){
            if(now-start<2)return pulse;
            pulse=Action::none; release=now;
            return Action::none;
        }
        if(!m.network && target>=0){
            if(target==m.selected){
                target=-1;
                if(click){pulse=Action::accept;start=now;}
                click=false;
                return pulse;
            }
            if(now-start>3){target=-1;click=false;clearHover();}
            return Action::none;
        }
        // The native selection animation gates further D-pad input for
        // five ticks. A second press during the tween is discarded.
        if(now-release<4 || target<0)return Action::none;
        if(waiting==m.selected){
            if(now-start<10)return Action::none;
            if(++retries>2){*this={};return Action::none;}
        }else retries=0;
        waiting=-1;
        start=now;
        if(target==m.selected){
            target=-1;
            if(click)pulse=Action::accept;
            click=false;
        }else{
            waiting=m.selected;
            pulse=target<m.selected?Action::up:Action::down;
        }
        return pulse;
    }
};
}
