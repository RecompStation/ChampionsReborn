#pragma once
#include "scene.hpp"
#include <bit>
#include <span>

namespace champions::render {
struct Corner {
    Vec screen;
    float u,v;
    std::array<std::uint8_t,4> color;
    Id fog{};
};
struct Triangle {
    Corner p[3];
    Material material;
    float area()const{
        auto a=p[1].screen-p[0].screen,b=p[2].screen-p[0].screen;
        return a.x*b.y-a.y*b.x;
    }
    // The integer backend uses top-left coverage and fixed-point texel
    // units. Never round already projected coordinates a second time.
    bool encode(Id* words,int* box,float scale,Id clipX,Id clipY)const{
        const float det=area();
        if(!det)return false;
        float sign=det>0?1.f:-1.f;
        words[1]=words[11]=0;
        // Low bits are edge ownership. The upper byte selects native shading.
        words[27]=0x80000000u|((material.combine&3)<<24)|(Id(material.textureAlpha)<<26);
        words[10]=std::bit_cast<Id>(1.f/det);
        Bounds bounds;
        for(Id i=0;i<3;++i){
            auto& a=p[i];
            bounds.add(a.screen);
            Vec d=p[(i+2)%3].screen-p[(i+1)%3].screen;
            if(d.y*sign<0 || (d.y==0 && d.x*sign>0))words[27]|=1u<<i;
            words[4+2*i]=std::bit_cast<Id>(a.screen.x);
            words[5+2*i]=std::bit_cast<Id>(a.screen.y);
            words[11]|=a.fog<<(8*i);
            words[12+i]=std::bit_cast<Id>(a.color);
            words[15+3*i]=std::bit_cast<Id>(a.u*(16*material.width));
            words[16+3*i]=std::bit_cast<Id>(a.v*(16*material.height));
            words[17+3*i]=std::bit_cast<Id>(1.f);
        }
        words[24]=Id(p[0].screen.z);
        words[25]=std::bit_cast<Id>(p[1].screen.z-p[0].screen.z);
        words[26]=std::bit_cast<Id>(p[2].screen.z-p[0].screen.z);
        auto first=[&](float x){return int(std::floor(std::ceil(x*scale)/scale));};
        box[0]=std::max(int(clipX&65535),first(bounds.lo.x));
        box[1]=std::max(int(clipY&65535),first(bounds.lo.y));
        box[2]=std::min({int(clipX>>16),2047,int(std::ceil(bounds.hi.x))-1});
        box[3]=std::min({int(clipY>>16),2047,int(std::ceil(bounds.hi.y))-1});
        return true;
    }
};
using Pixel=std::array<std::uint8_t,4>;
struct Image {
    Id w{},h{};
    std::span<const Pixel> rgba;
    Pixel sample(float u,float v)const{
        if(!std::isfinite(u) || !std::isfinite(v) || !w || !h || std::uint64_t(w)*h>rgba.size())return {255,255,255,255};
        auto wrap=[](float x,Id size){return std::min(size-1,Id((x-std::floor(x))*size));};
        return rgba[wrap(v,h)*w+wrap(u,w)];
    }
};
// CPU reference backend for independent scenes. Perspective-correct UVs,
// repeat sampling, alpha cutouts and a reciprocal depth buffer.
class Target {
    Id w,h;
    std::vector<float> depth;
    void raster(const Triangle& t,Image image){
        float area=t.area();
        if(!std::isfinite(area) || std::abs(area)<1.e-7f)return;
        Bounds b;
        for(auto& v:t.p)b.add(v.screen);
        int x0=int(std::clamp(b.lo.x,0.f,float(w))),x1=int(std::clamp(b.hi.x,0.f,float(w)));
        int y0=int(std::clamp(b.lo.y,0.f,float(h))),y1=int(std::clamp(b.hi.y,0.f,float(h)));
        for(int y=y0;y<=y1 && y<int(h);++y)for(int x=x0;x<=x1 && x<int(w);++x){
            float k[3],sum=0;
            bool inside=true;
            for(int i=0;i<3;i++){
                auto a=t.p[(i+1)%3].screen,b=t.p[(i+2)%3].screen;
                float weight=((a.x-x-.5f)*(b.y-y-.5f)-(a.y-y-.5f)*(b.x-x-.5f))/area;
                if(weight<0){inside=false;break;}
                k[i]=weight/t.p[i].screen.z;sum+=k[i];
            }
            auto at=y*w+x;
            if(!inside || !(sum>depth[at]))continue;
            float u=0,v=0,col[4]{};
            for(int i=0;i<3;i++){
                float f=k[i]/sum;
                u+=t.p[i].u*f;v+=t.p[i].v*f;
                for(int j=0;j<4;++j)col[j]+=t.p[i].color[j]*f;
            }
            auto tex=image.sample(u,v);
            Pixel result{};
            for(int j=0;j<4;++j){
                int v=int(col[j]+.5f),a=int(col[3]+.5f);
                if(image.w && image.h && (j!=3 || t.material.textureAlpha)){
                    auto mode=t.material.combine;
                    if(mode==1 || (j==3 && mode==3))v=tex[j];
                    else if(j==3 && mode==2)v=tex[j]+a;
                    else v=((tex[j]*v)>>7)+(mode>=2?a:0);
                }
                result[j]=std::uint8_t(std::clamp(v,0,255));
            }
            if(t.material.cutout && result[3]<128)continue;
            pixels[at]=result;depth[at]=sum;
        }
    }
public:
    std::vector<Pixel> pixels;
    Target(Id width,Id height):w(width),h(height),depth(std::size_t(w)*h),pixels(depth.size()){}
    void draw(const Scene& s,const Camera& view,std::span<const Image> maps={}){
        std::fill(depth.begin(),depth.end(),0.f);
        std::fill(pixels.begin(),pixels.end(),Pixel{});
        if(!view.valid())return;
        s.visit(view,[&](Id,const Transform& t,const Mesh& m){
            auto mat=s.materials[m.material];
            auto texture=mat.texture<maps.size()?maps[mat.texture]:Image{};
            for(Id j=m.first;j<m.first+m.count;j+=3){
                Corner src[3],cut[4];
                unsigned count=0;
                for(Id k=0;k<3;++k){
                    auto& v=s.vertices[s.indices[j+k]];
                    src[k]={view.pose.inverseRigid(t.point(v.position)),v.u,v.v,v.color};
                }
                constexpr float front=.1f;
                for(int k=0;k<3;++k){
                    auto a=src[k],b=src[(k+1)%3];
                    bool in=a.screen.z>=front;
                    if(in)cut[count++]=a;
                    if(in==(b.screen.z>=front))continue;
                    float f=(front-a.screen.z)/(b.screen.z-a.screen.z);
                    a.screen=a.screen+(b.screen-a.screen)*f;
                    a.screen.z=front;
                    a.u+=(b.u-a.u)*f;a.v+=(b.v-a.v)*f;
                    for(int c=0;c<4;++c)a.color[c]=std::uint8_t(a.color[c]+(int(b.color[c])-a.color[c])*f);
                    cut[count++]=a;
                }
                for(unsigned k=0;k<count;++k){
                    auto& v=cut[k].screen;
                    v.x=(1+view.fx*v.x/v.z)*w*.5f;
                    v.y=(1+view.fy*v.y/v.z)*h*.5f;
                }
                for(unsigned k=2;k<count;++k)raster({{cut[0],cut[k-1],cut[k]},mat},texture);
            }
        });
    }
};
}
