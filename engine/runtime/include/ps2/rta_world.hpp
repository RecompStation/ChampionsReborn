#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include "ps2/rta_visual.hpp"

namespace ps2::world {
// Keep the GS subpixel projection and reciprocal depth as the native
// triangle stream. Coverage and depth tests must still use the original XYZ.
struct Point { float x,y,z; };
struct Triangle {
    Point a,b,c;
    float det,dx,dy;
    bool setup(){
        float x=b.x-a.x,y=b.y-a.y,u=c.x-a.x,v=c.y-a.y;
        det=x*v-y*u;
        if(std::abs(det)<1.e-9f)return false;
        dx=((b.z-a.z)*v-(c.z-a.z)*y)/det;
        dy=((c.z-a.z)*x-(b.z-a.z)*u)/det;
        return true;
    }
    // Reconstruct an approximate view-space face normal from depth gradients.
    // XY is in fractions of the viewport, with Y increasing downwards.
    unsigned light() const {
        float x=dx*0.75f,y=dy;
        float z=a.z-(a.x-.5f)*dx-(a.y-.5f)*dy;
        float length=std::sqrt(x*x+y*y+z*z);
        if(!(length>0))return 128;
        float diffuse=(.46f*x+.64f*y+.61f*z)/length;
        return unsigned(std::clamp(128.f+20.f*(diffuse-.52f),106.f,140.f));
    }
};

// Screen depth proxy for short contact shadows. The render thread builds
// one per frame. No reads from live GS buffers or writes to game state.
struct Depth {
    static constexpr int width=320,height=224;
    std::array<std::uint32_t,width*height> values{};
    bool dirty=false,ready=false;
    void raster(Triangle t){
        for(auto p:{&t.a,&t.b,&t.c}){
            p->x*=width;
            p->y*=height;
        }
        if(!t.setup())return;
        auto a=t.a,b=t.b,c=t.c;
        int left=std::max(0,int(std::ceil(std::min({a.x,b.x,c.x})-.5f)));
        int right=std::min(width-1,int(std::floor(std::max({a.x,b.x,c.x})-.5f)));
        int top=std::max(0,int(std::ceil(std::min({a.y,b.y,c.y})-.5f)));
        int bottom=std::min(height-1,int(std::floor(std::max({a.y,b.y,c.y})-.5f)));
        for(int y=top;y<=bottom;++y){
            float v=y+.5f-a.y;
            for(int x=left;x<=right;++x){
                float u=x+.5f-a.x;
                float s=u*(c.y-a.y)-v*(c.x-a.x);
                float r=v*(b.x-a.x)-u*(b.y-a.y);
                if(t.det>0 ? (s<0||r<0||s+r>t.det) : (s>0||r>0||s+r<t.det))continue;
                auto &sample=values[y*width+x];
                sample=std::max(sample,unsigned(std::max(0.f,a.z+t.dx*u+t.dy*v)+.5f));
            }
        }
        dirty=true;
    }
};
inline Depth depth;

// The hub's opaque terrain pass and the final colour pass of solid
// objects use textured XYZ strips with depth writes. Skip sprites, HUD,
// depth-masked overlays, shadows already in the game and offscreen targets.
template<class Context,class Vertex>
inline unsigned material(const Context& c,unsigned attr,const Vertex* v,unsigned bits,unsigned lights){
    if(!(bits&(visual::lighting|visual::shadows|visual::grade|visual::post)))return 0;
    if((attr!=0x15c && attr!=0x11c) || (c.zbuf>>32&1) ||
       (c.test&0x70000)!=0x50000 || (c.frame>>32)!=0)return 0;
    unsigned w=((c.scissor>>16)&2047)+1,h=((c.scissor>>48)&2047)+1;
    if(w<480 || h<200 || w>1536 || h>640)return 0;
    for(int i=0;i<3;++i)if(!v[i].z || v[i].z>65535)return 0;
    auto point=[&](int i){
        return Point{(int(v[i].x)-int(c.xyoffset&65535))/(16.f*w),
                     (int(v[i].y)-int((c.xyoffset>>32)&65535))/(16.f*h),float(v[i].z)};
    };
    Triangle tri{point(0),point(1),point(2),0,0,0};
    if(!tri.setup())return 0;
    unsigned result=(bits&visual::grade)?0x200u:0;
    if(bits&visual::post)result|=0x20000000u;
    if(bits&visual::lighting){
        if(!lights)lights=(tri.light()-96)*0x1041u;
        result|=lights<<11;
    }
    if(bits&visual::shadows){
        depth.raster(tri);
        if(depth.ready)result|=0x400u;
    }
    return result;
}
} // namespace ps2::world
