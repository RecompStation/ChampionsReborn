#include "ps2/rta_keys.hpp"
#include "ps2/rta_hd_icons.hpp"
#include "ps2/rta_pointer.hpp"
#include "ps2/rta_type_data.hpp"
#include "rta_glyphs.hpp"
#include <cassert>
#include <fstream>
#include <iterator>
#include <span>
#include <vector>

using namespace ps2;
using namespace ps2::prompts;

static void keyboardLayout(){
    using namespace ps2::prompts::hd;
    static constexpr const char* keys[]={
        "A","B","C","D","E","F","G","H","I","J",
        "K","L","M","N","O","P","Q","R","S","T",
        "U","V","W","X","Y","Z","1","2","3","4",
        "5","6","7","8","9","0","-","=","[","]",
        ";","'",",",".","/","\\","`","ISO","ESC","TAB",
        "CAP","BSP","LCT","RCT","LAT","RAT","LWN","RWN","APP","PRT",
        "INS","DEL","HOM","END","PGU","PGD","PAU","SCR","NUM","NEN",
        "N1","N2","N3","N4","N5","N6","N7","N8","N9","N0",
        "N/","N*","N-","N+","N.","F1","F2","F3","F4","F5",
        "F6","F7","F8","F9","F10","F11","F12","F13","F14","F15",
        "F16","F17","F18","F19","F20","F21","F22","F23","F24","LFT",
        "UP","DN","RGT","ENT","LSH","RSH","SPC","M4","M5","#",
        "N,","N=","LMB","MMB","RMB","WU",
        "WD"
    };
    keyboard=true;
    std::vector<std::vector<Pixel>> seen;
    for(unsigned start=0;start<std::size(keys);start+=10){
        unsigned n=std::min(10u,unsigned(std::size(keys))-start);
        for(unsigned i=0;i<n;i++)labels[i]=pack(keys[start+i]);
        ++revision;
        auto page=atlas();
        for(unsigned i=0;i<n;i++){
            std::vector<Pixel> ink;
            for(unsigned j=12;j<tile-12;j++){
                auto p=page->rgba.begin()+(top(i)+j)*page->width+left(i);
                ink.insert(ink.end(),p+12,p+tile-12);
            }
            assert(std::count_if(ink.begin(),ink.end(),[](auto p){return p[1]>205;})>40);
            assert(std::find(seen.begin(),seen.end(),ink)==seen.end());
            seen.push_back(std::move(ink));
        }
    }
}

static void hdIcons(){
    using namespace ps2::prompts::hd;
    keyboard=false;
    xboxIcons=false;
    auto ps=atlas();
    xboxIcons=true;
    auto xb=atlas();
    keyboard=true;
    const char* keys[]={"LMB","MMB","RMB","SPC","LSH","ENT","RSH","BSP","E","888"};
    for(unsigned i=0;i<10;i++)labels[i]=pack(keys[i]);
    ++revision;
    auto kb=atlas();
    for(unsigned i=0;i<10;i++){
        assert(iconSlot(i<4?123+i:127+i)==int(i));
        auto cell=[&](auto& page){
            std::vector<Pixel> pixels;
            for(unsigned j=0;j<tile;j++){
                auto p=page->rgba.begin()+(top(i)+j)*page->width+left(i);
                pixels.insert(pixels.end(),p,p+tile);
            }
            assert(!pixels.front()[3] && !pixels.back()[3]);
            assert(std::count_if(pixels.begin(),pixels.end(),[](auto p){
                return std::max({p[0],p[1],p[2]})>220 && p[3]==255;
            })>200);
            return pixels;
        };
        auto a=cell(ps),b=cell(xb),c=cell(kb);
        assert(a!=b && b!=c && a!=c);
    }
    for(unsigned c=127;c<=130;c++)assert(iconSlot(c)<0);
    assert(atlas()==kb);
    labels[9]=pack("F12");
    ++revision;
    assert(atlas()->rgba!=kb->rgba);
    keyboard=false;
    assert(atlas()==xb);
    xboxIcons=false;
    assert(atlas()==ps);
}

template<size_t N>
void check(const char* file,const glyphs::Edit (&edits)[N],unsigned marker,
           const unsigned char* colors,const unsigned sizes[][2]){
    std::ifstream in(file,std::ios::binary);
    std::vector<unsigned char> font(std::istreambuf_iterator<char>(in),{});
    const auto original=font;
    // Each printable disc character maps to both faces. Controller symbols
    // and the space advance must continue to use the disc layout.
    for(auto& face:ps2::type::faces){
        unsigned lastCode=0;
        for(auto& g:face){
            assert(g.code>lastCode && g.advance>0);
            assert(g.x+g.w<=640 && g.y+g.h<=ps2::type::height);
            lastCode=g.code;
        }
        for(unsigned i=532;i<2884;i+=16){
            unsigned c=font.at(i)+256u*font.at(i+1);
            bool found=false;
            for(auto& g:face)found|=g.code==c;
            assert(found==((c>32 && c<123) || c>=161));
        }
    }
    unsigned last=0,writes=0;
    auto draw=[&](bool xbox,bool keys){
        writes=0;
        render(edits,N,marker,colors,sizes,glyphs::letters,xbox,keys,last,
            [&](unsigned i){return font.at(i);},
            [&](unsigned i,unsigned char v){font.at(i)=v;++writes;});
    };
    const char* names[]={"E","RMB","LMB","SPC","LSH","Q","F","R","C","X"};
    for(unsigned i=0;i<10;i++)labels[i]=pack(names[i]);
    ++revision;
    draw(false,true);
    assert(writes==N);
    auto first=font;
    unsigned p=0;
    for(int k=0;k<10;++k){
        unsigned ink=0;
        for(unsigned j=0;j<sizes[k][0]*sizes[k][1];++j){
            auto c=font.at(edits[p++].offset);
            const int w=sizes[k][0],h=sizes[k][1],x=j%w,y=j/w;
            if(c==colors[5] || c==colors[7]){
                ++ink;
                assert(x>=3 && x<w-3 && y>=3 && y<h-3);
            }
        }
        assert(ink>0);
    }
    draw(true,true);
    assert(!writes);
    // Exercise the narrowest slot with a three-letter custom binding.
    for(auto& label:labels)label=pack("BSP");
    ++revision;
    draw(false,true);
    p=0;
    for(auto &size:std::span(sizes,10)){
        unsigned w=size[0],h=size[1],left=(w-11)/2;
        for(unsigned x=0;x<11;++x){
            bool ink=false;
            for(unsigned y=0;y<h;++y){
                auto c=font.at(edits[p+y*w+left+x].offset);
                ink|=c==colors[5] || c==colors[7];
            }
            assert(ink==(x%4!=3));
        }
        p+=w*h;
    }
    first=font;
    labels[0]=pack("T");
    ++revision;
    draw(true,true);
    assert(writes==N && first.at(edits[marker].offset)!=font.at(edits[marker].offset));
    draw(true,false);
    for(auto &e:edits)assert(font.at(e.offset)==e.xbox);
    draw(true,true);
    assert(writes==N);
    draw(false,false);
    assert(font==original);
    font.at(edits[0].offset)^=1;
    draw(false,true);
    assert(!writes);
}

void menuPointer(){
    using namespace ps2::pointer;
    // A partial last row stays accessible vertically. Horizontal movement
    // wraps across pages, including a filtered roster with only one class.
    assert(ClassGrid::move(3,7,0x4000)==6);
    assert(ClassGrid::move(6,7,0x1000)==2);
    assert(ClassGrid::move(7,10,0x2000)==8);
    assert(ClassGrid::move(0,10,0x8000)==9);
    assert(ClassGrid::move(0,1,0x1000)==0);
    begin(77,5);
    drawing.importRows(5,13,17);
    publish(80);
    browser(80,77,9,false,0,5,0);
    auto imports=snapshot();
    assert(imports.hit(408,220,1280,896,640.f/448)==5);
    assert(imports.hit(408,628,1280,896,640.f/448)==17);
    assert(imports.hit(900,220,1280,896,640.f/448)==-1);
    Navigation pick;
    pick.point(imports,6,true);
    assert(takeHover(81,77,5,Screen::imports)==6);
    assert(pick.tick(imports,81)==Action::none);
    begin(77,0);
    drawing.importRows(0,13,6);
    publish(82);
    assert(pick.tick(snapshot(),82)==Action::accept);
    begin(88,0);
    drawing.screen=Screen::classes;
    for(unsigned i=0;i<7;++i)
        drawing.rows[drawing.count++]={int(i),ClassGrid::x(i),ClassGrid::y(i),29};
    publish(90);
    auto grid=snapshot();
    for(int i=0;i<7;++i)
        assert(grid.hit(2*ClassGrid::x(i),2*ClassGrid::y(i),1280,896,640.f/448)==i);
    assert(grid.hit(500,244,1280,896,640.f/448)==-1);
    assert(grid.hit(140,310,1280,896,640.f/448)==-1);
    requestHover(grid,5);
    assert(takeHover(91,88,0,Screen::classes)==5);
    begin(100,0);
    drawing.selected=0;
    drawing.row(0,320,191,200,0,0);
    drawing.row(1,320,213,200,5,0); // disabled
    drawing.row(2,320,235,200,0,1); // hidden
    drawing.row(3,320,235,200,0,0);
    publish(100);
    auto menu=snapshot();
    assert(menu.live(102) && !menu.live(103));
    assert(menu.hit(640,360,1280,720,16.f/9)==-1);
    assert(menu.hit(640,396,1280,720,16.f/9)==3);
    assert(menu.hit(960,500,1920,1080,4.f/3)==0);
    assert(menu.hit(100,500,1920,1080,4.f/3)==-1);
    Navigation nav;
    nav.point(menu,1,false); // disabled
    assert(takeHover(100,100,0,Screen::list)==-1);
    nav.point(menu,3,false);
    nav.point(menu,0,false);
    assert(takeHover(100,100,0,Screen::list)==0);
    assert(takeHover(100,100,0,Screen::list)==-1);
    nav.point(menu,3,true);
    assert(nav.tick(menu,100)==Action::none);
    nav.point(menu,0,false);
    assert(takeHover(101,100,0,Screen::list)==3);
    menu.selected=3;
    assert(nav.tick(menu,101)==Action::accept);
    nav={};
    nav.point(menu,0,false);
    assert(takeHover(103,100,0,Screen::list)==-1);
    nav={};
    menu.selected=0;
    menu.network=true; // synchronized menus still use pad navigation
    nav.point(menu,3,true);
    assert(nav.tick(menu,100)==Action::down);
    nav.point(menu,0,false); // motion after click must not retarget
    assert(nav.tick(menu,102)==Action::none);
    menu.frame=104;
    assert(nav.tick(menu,104)==Action::none);
    menu.selected=3;
    assert(nav.tick(menu,105)==Action::none);
    assert(nav.tick(menu,106)==Action::accept);
    menu.page=1;
    assert(nav.tick(menu,106)==Action::none);
    nav.point(menu,0,false);
    assert(nav.tick(menu,106)==Action::up);
    assert(nav.tick(menu,107)==Action::none); // stale menu
    menu.frame=110;
    assert(nav.tick(menu,110,Action::back)==Action::back);

    nav={};
    browser(200,2000,4,false,2,7,6);
    menu=snapshot();
    auto slot=[&](int y){return menu.hit(320,y,640,448,640.f/448);};
    assert(slot(133)==-1 && slot(134)==2 && slot(150)==2 && slot(151)==3);
    assert(slot(218)==6 && slot(219)==-1);
    nav.point(menu,slot(151),true);
    assert(nav.tick(menu,200)==Action::none);
    assert(takeHover(200,2000,4,Screen::slots)==3);
    browser(201,2000,3,false,0,7,0);
    assert(snapshot().screen==Screen::question);
    assert(nav.tick(snapshot(),201)==Action::none);
    browser(202,2000,3,true,5,7,5);
    menu=snapshot();
    assert(slot(168)==7 && slot(185)==-1); // new save
    browser(203,2000,4,false,5,7,5);
    menu=snapshot();
    assert(slot(168)==-1); // no empty destination when loading

    // Host lobby with Start Game disabled. Only right-panel actions respond.
    begin(2500,774);
    drawing.selected=0;
    for(unsigned j=1;j<6;++j)drawing.lobbyRow(j,196+26*j);
    publish(205);
    menu=snapshot();
    auto lobbyHit=[&](int x,int y){return menu.hit(x*2,y*2,1280,896,640.f/448);};
    assert(lobbyHit(197,241)==-1 && lobbyHit(504,207)==-1);
    assert(lobbyHit(504,233)==1 && lobbyHit(504,285)==3);
    nav={};
    nav.point(menu,3,true);
    assert(takeHover(205,2500,774,Screen::list)==3);
    begin(2500,2821); // mode picker reuses the same game table
    drawing.selected=3;
    drawing.row(3,320,240,200,0,0);
    publish(206);
    assert(nav.tick(snapshot(),206)==Action::none);

    inventory(210,3000,0,320,{380,120},false,0);
    aim(3000,{455,213});
    assert(inventory(211,3001,1,0,{},false,0).x==-1);
    auto move=inventory(211,3000,0,320,{},false,0);
    assert(move.x==455 && move.y==213);
    assert(inventory(212,3000,0,320,move,false,0).x==-1);
    aim(3000,{360,100});
    assert(inventory(213,3000,0,320,move,true,0).x==-1);
    assert(snapshot().network && snapshot().tip.x==455);
}

int main(){
    keyboardLayout();
    hdIcons();
    menuPointer();
    static_assert(steamDeckPad(0x28de,0x1205,""));
    static_assert(steamDeckPad(0,0,"Steam Deck Controller"));
    static_assert(!steamDeckPad(0,0,"Generic Controller"));
    static_assert(!steamDeckPad(0,0,"Nintendo Switch Pro Controller"));
    Activity device;
    int axes[6]{};
    device.sample(1,0,axes);
    assert(keyboard);
    axes[0]=2000;
    device.sample(1,0,axes);
    assert(keyboard);
    axes[0]=22000;
    device.sample(1,0,axes);
    device.sample(1,0,axes);
    assert(!keyboard);
    device.sample(3,0,axes);
    assert(keyboard);
    assert(device.sample(3,1,axes));
    assert(!device.sample(3,1,axes)); // held inputs cannot steal prompts
    Activity other;
    assert(other.sample(0,2,axes));
    assert(!device.sample(3,1,axes));
    assert(!keyboard);
    using namespace glyphs;
    check("med",med,medMarker,medColors,medSizes);
    check("small",small,smallMarker,smallColors,smallSizes);
}
