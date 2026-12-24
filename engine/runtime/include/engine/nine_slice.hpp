#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>

namespace engine::ui {
// Half-open bounds. Source coordinates are in texture pixels, destination
// coordinates are in logical UI units until the final transform.
struct Rect {
    float left{},top{},right{},bottom{};
    float width()const{return right-left;}
    float height()const{return bottom-top;}
    bool valid()const{
        return width()>0 && height()>0 && std::isfinite(width()) && std::isfinite(height());
    }
};
struct Insets {float left{},top{},right{},bottom{};};
struct Transform {
    float sx=1,sy=1,dx=0,dy=0;
    Rect operator()(Rect r)const{
        return {r.left*sx+dx,r.top*sy+dy,r.right*sx+dx,r.bottom*sy+dy};
    }
};
enum class Fill {stretch,tile};
template<class Texture> struct Region {
    Texture texture{};
    Rect source{};
    // Zero uses one logical unit per source pixel.
    float repeatWidth{},repeatHeight{};
};
namespace detail {
inline bool grid(Rect r,Insets p,std::array<Rect,9>& cells){
    if(!r.valid() || !(p.left>=0 && p.right>=0 && p.top>=0 && p.bottom>=0) ||
       !std::isfinite(p.left+p.right) || !std::isfinite(p.top+p.bottom))return false;
    auto cuts=[](float a,float b,float first,float last){
        // Collapse the centre before reducing the borders proportionally.
        if(first+last>=b-a){
            float seam=a+(b-a)*(first/(first+last));
            return std::array{a,seam,seam,b};
        }
        return std::array{a,a+first,std::max(a+first,b-last),b};
    };
    auto x=cuts(r.left,r.right,p.left,p.right),y=cuts(r.top,r.bottom,p.top,p.bottom);
    for(int i=0;i<9;++i){
        int col=i%3,row=i/3;
        cells[i]={x[col],y[row],x[col+1],y[row+1]};
    }
    return true;
}
}

// Texture may be a resource handle, a shared image or an adapter texture ID.
// emit(texture, destination, source) submits a textured quad to the UI batch.
// A rejected panel emits no quads, allowing a caller to draw a fallback.
template<class Texture> struct NineSlice {
    std::array<Region<Texture>,9> pieces{}; // row-major, centre at index 4
    Insets borders{};
    Fill horizontal=Fill::stretch,vertical=Fill::stretch,center=Fill::stretch;
    bool drawCenter=true;

    // Source margins and destination borders are independent, e.g. for HD art.
    bool atlas(const Texture& texture,Rect source,Insets margins){
        std::array<Rect,9> cells;
        if(!detail::grid(source,margins,cells) || margins.left+margins.right>source.width() ||
           margins.top+margins.bottom>source.height())return false;
        for(int i=0;i<9;++i)pieces[i]={texture,cells[i]};
        return true;
    }

    // Submit trim first, then backing for a front-to-back UI list. Optional
    // backing rectangles replace the centre cell under transparent trim.
    template<class Emit>
    bool draw(Rect bounds,Emit emit,Transform transform={},std::span<const Rect> backing={},
              std::size_t budget=8192)const{
        std::array<Rect,9> cells;
        if(!detail::grid(bounds,borders,cells) || !transform(bounds).valid())return false;
        auto pass=[&](bool submit){
            auto paint=[&](int i,Rect dst){
                const auto& part=pieces[i];
                Rect src=part.source;
                if(!src.valid() || !transform(dst).valid())return false;
                bool tileX=i==4?center==Fill::tile:(i%3==1 && horizontal==Fill::tile);
                bool tileY=i==4?center==Fill::tile:(i/3==1 && vertical==Fill::tile);
                float w=tileX?(part.repeatWidth==0?src.width():part.repeatWidth):dst.width();
                float h=tileY?(part.repeatHeight==0?src.height():part.repeatHeight):dst.height();
                if(!(w>0 && h>0 && std::isfinite(w) && std::isfinite(h)))return false;
                double nx=std::ceil(double(dst.width())/w),ny=std::ceil(double(dst.height())/h);
                if(!submit){
                    if(nx*ny>double(budget))return false;
                    budget-=std::size_t(nx*ny);
                    return true;
                }
                for(std::size_t y=0;y<std::size_t(ny);++y){
                    float t=dst.top+y*h,b=y+1==std::size_t(ny)?dst.bottom:dst.top+(y+1)*h;
                    for(std::size_t x=0;x<std::size_t(nx);++x){
                        float l=dst.left+x*w,r=x+1==std::size_t(nx)?dst.right:dst.left+(x+1)*w;
                        Rect uv=src;
                        if(tileX && r-l<w)uv.right=src.left+src.width()*((r-l)/w);
                        if(tileY && b-t<h)uv.bottom=src.top+src.height()*((b-t)/h);
                        emit(part.texture,transform({l,t,r,b}),uv);
                    }
                }
                return true;
            };
            for(int i=0;i<9;++i)if(i!=4 && cells[i].valid() && !paint(i,cells[i]))return false;
            if(!drawCenter)return true;
            if(backing.empty())return !cells[4].valid() || paint(4,cells[4]);
            for(auto r:backing){
                if(r.left<bounds.left || r.top<bounds.top || r.right>bounds.right ||
                   r.bottom>bounds.bottom || !paint(4,r))return false;
            }
            return true;
        };
        return pass(false) && pass(true);
    }
};
}
