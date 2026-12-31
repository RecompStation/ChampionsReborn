// C++20 standalone. Pass "bench" to compare ordinary heap allocations
// against the previous header without requiring its allocation target.
#include "champions/frame.hpp"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <new>

using namespace champions::display;

static std::size_t allocations{};
void* operator new(std::size_t size){
    ++allocations;
    if(auto p=std::malloc(size?size:1))return p;
    throw std::bad_alloc();
}
void operator delete(void* p)noexcept{std::free(p);}
void operator delete(void* p,std::size_t)noexcept{std::free(p);}

static Interface panel(unsigned count){
    Interface ui;
    for(unsigned i=0;i<count;i++){
        auto page=std::make_shared<Texture>();
        page->width=page->height=1;
        page->rgba.push_back({std::uint8_t(i),5,7,255});
        float x=float(i%24)*12-150;
        ui.sprites.push_back({page,i,x,0,0,0,x+8,8,1,1,0,0,640,448});
    }
    return ui;
}

static void build(Frame& frame,const Interface& ui,unsigned n,unsigned tick){
    frame.clear();
    frame.gameplay=frame.direct=true;
    frame.w=320;frame.h=224;
    champions::lighting::Frame light;
    light.ready=true;
    light.camera.fx=light.camera.fy=1;
    light.count=tick%2?16:1;
    if(tick%2)light.sky={{1,2,3},{4,5,6},{0,0,1}};
    frame.packLighting(light,0,1);
    assert(frame.gpuLight && frame.texels.size()==176);
    assert(frame.texels[2]==light.count);
    assert(frame.texels[35]==std::bit_cast<unsigned>(tick%2?1.f:0.f));
    assert(frame.texels[38]==std::bit_cast<unsigned>(tick%2?4.f:0.f));
    for(unsigned i=0;i<n;i++){
        auto key=(tick&1?1ull<<63:0)+(i*37)%n;
        champions::render::Pixel p{std::uint8_t(i^tick),3,4,255};
        unsigned at=frame.bind(key,{1,1,{&p,1}});
        assert(at==176+2*i && frame.offsets.at(key)==at);
        assert(frame.texels[at]==65537 && frame.texels[at+1]==std::bit_cast<unsigned>(p));
        assert(frame.bind(key,{})==at);
    }
    frame.appendInterface(ui);
    assert(!frame.failed && frame.sprites==ui.sprites.size());
    assert(frame.offsets.size()==n+ui.sprites.size());
    assert(frame.vertices.size()==ui.sprites.size()*6);
    for(unsigned i=0;i<ui.sprites.size();i++){
        auto& v=frame.vertices[6*i];
        const auto& src=ui.sprites[ui.sprites.size()-1-i];
        assert(v.color==src.color && v.texture==176+2*(n+i));
        assert(frame.texels[v.texture+1]==std::bit_cast<unsigned>(src.image->rgba[0]));
    }
    frame.layoutInterface(120,true);
}

int main(int argc,char**){
    auto ui=panel(20);
    Frame frame;
    build(frame,ui,256,1);
    auto saved=frame;
    build(frame,panel(512),1024,0); // overflow both bounded caches
    build(frame,ui,256,1);
    assert(frame.texels==saved.texels && frame.offsets==saved.offsets);
    assert(!std::memcmp(frame.vertices.data(),saved.vertices.data(),frame.vertices.size()*sizeof(Vtx)));
    constexpr unsigned rounds=1000;
    auto start=std::chrono::steady_clock::now();
    auto before=allocations;
    for(unsigned i=0;i<rounds;i++)build(frame,ui,256,i);
    auto count=allocations-before;
    auto us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
    std::printf("Frame scratch: %zu ordinary allocations in %u frames, %.2f us/frame\n",count,rounds,us/rounds);
    if(argc==1)assert(!count);
}
