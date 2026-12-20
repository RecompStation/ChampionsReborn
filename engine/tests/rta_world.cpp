// Standalone C++20 regression checks for world geometry and visual controls.
#include "ps2/rta_mesh.hpp"
#include "ps2/rta_world.hpp"
#include <cassert>
#include <cstring>

int main(){
    using namespace ps2;
    using namespace ps2::mesh;
    Quad ram[1024]{};
    for(int i=0;i<4;++i)ram[i][i]=std::bit_cast<unsigned>(1.f);
    ram[2][3]=std::bit_cast<unsigned>(1.f);
    auto* in=ram+256;
    in[0][0]=16;
    in[1][1]=16;
    for(unsigned i=0;i<3;++i){
        in[3+i][2]=std::bit_cast<unsigned>(-127);
        in[8+i][0]=3*i;
    }
    in[12]={0x8003,0x30ae4000,0x413,0};
    auto* bytes=reinterpret_cast<const unsigned char*>(ram);
    Surface terrainBatch{};
    assert(terrainBatch.decode(bytes,256,3,false));
    Quad original[10]{},copy[10]{};
    original[0]=in[12];
    original[1]={40,80,0,0};
    auto* src=reinterpret_cast<const unsigned char*>(original);
    auto* dst=reinterpret_cast<unsigned char*>(copy);
    assert(terrainBatch.shade(src,10,dst));
    assert(copy[1][0]==40 && copy[1][1]==80 && copy[1][2]!=0);
    assert(original[1][2]==0);
    for(unsigned i=1;i<10;++i)if(i%3!=1)assert(copy[i]==original[i]);
    assert(!terrainBatch.shade(src,9,dst));
    in[10][0]=0x7fff;
    Surface invalid{};
    assert(!invalid.decode(bytes,256,3,false));

    struct Context {
        std::uint64_t scissor=(447ull<<48)|(1279ull<<16),xyoffset=0;
        std::uint64_t zbuf=0,test=0x587f4,frame=0;
    } ctx;
    struct Vertex {unsigned x,y,z;};
    Vertex v[]={{0,0,1000},{10240,0,1000},{0,3584,1000}};
    unsigned all=visual::mask;
    assert(!world::material(ctx,0x156,v,all,0));
    assert(!world::material(ctx,0x15c,v,0,0));
    ctx.zbuf=1ull<<32;
    assert(!world::material(ctx,0x15c,v,all,0));
    ctx.zbuf=0;
    for(unsigned effect:{visual::occlusion,visual::bloom,visual::haze}){
        assert(world::material(ctx,0x15c,v,effect,0)==0x20000000u);
        assert(!world::material(ctx,0x156,v,effect,0));
        assert(!world::depth.dirty);
    }
    auto flags=world::material(ctx,0x15c,v,all,copy[7][2]);
    assert((flags&0x20000000u) && ((flags>>11)&0x3ffffu)==copy[7][2] && (flags&0x200) && !(flags&0x400));
    assert(world::depth.values[0]==1000 && !world::depth.values.back());
    world::depth.ready=true;
    for(auto &p:v)p.z=700;
    assert(world::material(ctx,0x15c,v,visual::shadows,0)==0x400);
    assert(world::depth.values[0]==1000);
    visual::settings=0;
    assert(visual::look(5)==4);
    visual::settings=visual::smooth;
    assert(visual::look(2)==3);
}
