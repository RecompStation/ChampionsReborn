#include "engine/nine_slice.hpp"
#include <cstdlib>
#include <limits>
#include <vector>

using namespace engine::ui;
static void check(bool ok){if(!ok)std::abort();}
int main(){
    struct Quad {int tex;Rect dst,src;};
    std::vector<Quad> out;
    auto emit=[&](int tex,Rect dst,Rect src){out.push_back({tex,dst,src});};
    NineSlice<int> p;
    p.borders={2,3,4,5};
    check(p.atlas(42,{8,12,28,36},{4,6,8,10}));
    check(p.draw({0,0,19,21},emit,{1.25f,2,-10,-5}));
    check(out.size()==9 && out[8].tex==42);
    check(out[0].dst.left==-10 && out[0].dst.top==-5);
    check(out[0].dst.right==out[1].dst.left && out[0].dst.bottom==out[3].dst.top);
    check(out[8].src.left==12 && out[8].src.top==18 && out[8].src.width()==8);
    check(out[8].dst.width()==16.25f && out[8].dst.height()==26);
    out.clear();
    check(p.draw({0,0,3,4},emit) && out.size()==4);
    check(out[0].dst.right==1 && out[0].dst.bottom==1.5f);
    check(out[1].dst.left==1 && out[2].dst.top==1.5f);
    out.clear();
    for(int i=0;i<9;++i)p.pieces[i]={100+i,{4,5,16,13},6,4};
    p.horizontal=p.vertical=p.center=Fill::tile;
    // Interior is 13 x 9. Four corners, twelve edge tiles, nine centre tiles.
    check(!p.draw({0,0,19,17},emit,{}, {},24) && out.empty());
    check(p.draw({0,0,19,17},emit,{}, {},25) && out.size()==25);
    auto last=out.back();
    check(last.tex==104 && last.dst.width()==1 && last.dst.height()==1);
    check(last.src.width()==2 && last.src.height()==2);
    check(out[3].src.width()==2 && out[3].src.height()==8);
    float area=0;
    for(auto q:out)area+=q.dst.width()*q.dst.height();
    check(area==19*17);
    out.clear();
    p.drawCenter=false;
    check(p.draw({0,0,19,17},emit) && out.size()==16);
    out.clear();
    p.drawCenter=true;
    p.pieces[4].repeatWidth=std::numeric_limits<float>::min();
    check(!p.draw({0,0,19,17},emit) && out.empty());
    check(!p.draw({0,0,0,17},emit) && out.empty());
    check(!p.atlas(10,{0,0,5,5},{4,3,4,3}));
}
