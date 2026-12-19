#pragma once
#include "scene.hpp"

namespace engine::render {
// Small opaque reference backend for fully in-front meshes. No window,
// driver or game services. Larger Z is nearer. Reject near-plane crossings.
class ReferenceTarget {
    unsigned width,height;
    std::vector<float> depth;
    struct Vertex {float x,y,z,q,u,v;PreviewLight::RGB shade;};
    void triangle(Vertex a,Vertex b,Vertex c,Image image,bool cutout){
        auto edge=[](Vertex p,Vertex q,float x,float y){
            return (x-p.x)*(q.y-p.y)-(y-p.y)*(q.x-p.x);
        };
        float area=edge(a,b,c.x,c.y);
        if(!std::isfinite(area) || std::abs(area)<1.e-6f)return;
        auto bound=[](float x,unsigned max){return unsigned(std::clamp(x,0.f,float(max)));};
        auto left=bound(std::min({a.x,b.x,c.x}),width);
        auto right=bound(std::ceil(std::max({a.x,b.x,c.x})),width);
        auto top=bound(std::min({a.y,b.y,c.y}),height);
        auto bottom=bound(std::ceil(std::max({a.y,b.y,c.y})),height);
        for(unsigned y=top;y<bottom;++y)for(unsigned x=left;x<right;++x){
            float i=edge(b,c,x+.5f,y+.5f)/area;
            float j=edge(c,a,x+.5f,y+.5f)/area;
            float k=edge(a,b,x+.5f,y+.5f)/area;
            if(i<0 || j<0 || k<0)continue;
            auto at=std::size_t(y)*width+x;
            float z=i*a.z+j*b.z+k*c.z;
            if(z<=depth[at])continue;
            i*=a.q;j*=b.q;k*=c.q;
            float sum=i+j+k;
            Pixel color=image.sample((i*a.u+j*b.u+k*c.u)/sum,(i*a.v+j*b.v+k*c.v)/sum);
            if(cutout && color[3]<128)continue;
            for(unsigned t=0;t<3;++t){
                float value=color[t]*(i*a.shade[t]+j*b.shade[t]+k*c.shade[t])/sum;
                color[t]=std::uint8_t(std::clamp(value+.5f,0.f,255.f));
            }
            pixels[at]=color;depth[at]=z;
        }
    }
public:
    std::vector<Pixel> pixels;
    ReferenceTarget(unsigned w,unsigned h):width(w),height(h),depth(std::size_t(w)*h),pixels(depth.size()){}
    template<class Frame> bool render(const Frame& frame,MaterialBindings bindings,Pixel background){
        std::fill(pixels.begin(),pixels.end(),background);
        std::fill(depth.begin(),depth.end(),-std::numeric_limits<float>::infinity());
        std::vector<Vertex> vertices;
        for(auto& draw:frame.draws){
            if(!bindings.resident(draw.material))return false;
            auto image=bindings.image(draw.material);
            auto& mesh=*draw.mesh;
            if(mesh.indices.size()%3 || std::any_of(mesh.indices.begin(),mesh.indices.end(),
                [&](unsigned i){return i>=mesh.points.size();}))return false;
            vertices.resize(mesh.points.size());
            bool valid=true;
            if(!draw.project([&](unsigned index,auto p,auto n){
                for(auto f:p)if(!std::isfinite(f)){valid=false;return;}
                if(p[3]<=0){valid=false;return;}
                auto uv=mesh.texels[index];
                float q=1.f/p[3];
                PreviewLight::RGB shade{1,1,1};
                if(frame.light.enabled){
                    float l=std::hypot(n[0],n[1],n[3]);
                    if(!(l>0)){valid=false;return;}
                    shade=frame.light.shade(n[0]/l,n[1]/l,n[3]/l);
                }
                vertices[index]={(1+p[0]*q)*width*.5f,(1-p[1]*q)*height*.5f,p[2]*q,q,uv.u/image.w,uv.v/image.h,shade};
            }) || !valid)return false;
            for(std::size_t i=2;i<mesh.indices.size();i+=3)
                triangle(vertices[mesh.indices[i-2]],vertices[mesh.indices[i-1]],vertices[mesh.indices[i]],
                         image,bindings.materials[draw.material].cutout);
        }
        return true;
    }
};
}
