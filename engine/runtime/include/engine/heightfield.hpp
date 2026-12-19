#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace engine {
struct NativePrecision {
    static float convert(double value){return float(value);}
};

// An indexed set of oriented height patches. Keep the highest-surface
// query distinct from nearby walkable support (bridges and overhangs).
// Producers supply signed elevations in world units, never packed source
// samples. Sampling density and broad-phase cell density are independent.
template<class Precision=NativePrecision>
struct HeightField {
    float samplesPerUnit=1;
    float maxRadius=1;
    struct Patch {
        int left,top,right,bottom;
        float x,y,c,s;
        int z;
        bool mirrored;
        int u,v;
        unsigned width,height,first;
        int minimum=-32768;
    };
    int originX{},originY{};
    unsigned columns{},rows{};
    float inverseCell{};
    std::vector<Patch> patches;
    std::vector<unsigned> starts,indices;
    std::vector<std::int16_t> heights;

    static float truncateFloat(double value){return Precision::convert(value);}
    static float product(float a,float b){return truncateFloat(double(a)*b);}
    // Probe lattice points strictly inside a circular footprint. A point
    // above the step limit must not hide a lower floor at the same XY.
    // This is a comparison query, not authority over character movement.
    std::optional<int> support(float x,float y,float ceiling,float radius)const{
        if(!(radius>0 && radius<=maxRadius && samplesPerUnit>0 && inverseCell>0 && inverseCell<=1 &&
             std::isfinite(ceiling) && std::abs(x)<1e6f && std::abs(y)<1e6f))return {};
        auto cell=[&](float v){return int(std::floor(product(v,inverseCell)));};
        auto left=std::max(cell(x-radius),originX);
        auto right=std::min(cell(x+radius),(originX+int(columns))-1);
        auto top=std::max(cell(y-radius),originY);
        auto bottom=std::min(cell(y+radius),(originY+int(rows))-1);
        float r=radius*samplesPerUnit;
        std::optional<int> result;
        for(int row=top;row<=bottom;++row)for(int col=left;col<=right;++col){
            auto n=std::size_t(row-originY)*columns+(col-originX);
            for(unsigned i=starts[n];i<starts[n+1];++i){
                auto& p=patches[indices[i]];
                if(ceiling<p.z+p.minimum)continue;
                if(x+radius<p.left || x-radius>p.right || y+radius<p.top || y-radius>p.bottom)continue;
                float dx=truncateFloat(double(x)-p.x),dy=truncateFloat(double(y)-p.y);
                float u=truncateFloat(double(product(dx,p.c))+product(dy,p.s))*samplesPerUnit;
                float v=truncateFloat(double(product(dy,p.c))-product(dx,p.s))*(p.mirrored?-samplesPerUnit:samplesPerUnit);
                double localU=double(u)-p.u,localV=double(v)-p.v;
                if(!(localU>=-r && localU<p.width+r && localV>=-r && localV<p.height+r))continue;
                int endY=std::min(int(p.height),int(std::ceil(localV+r)));
                int endX=std::min(int(p.width),int(std::ceil(localU+r)));
                for(int j=std::max(0,int(std::floor(localV-r)));j<endY;j++)
                for(int k=std::max(0,int(std::floor(localU-r)));k<endX;k++){
                    float a=truncateFloat(k-localU),b=truncateFloat(j-localV);
                    if(truncateFloat(double(product(a,a))+product(b,b))>=product(r,r))continue;
                    int h=p.z+heights[p.first+j*p.width+k];
                    if(h<=ceiling && (!result || h>*result))result=h;
                }
            }
        }
        return result;
    }
    float nearbyHeight(float x,float y,float base,float reach)const{
        const auto upper=highest(x,y);
        return upper && std::abs(*upper-base)<=reach?float(*upper):base;
    }
    std::optional<int> highest(float x,float y)const{
        float col=std::floor(product(x,inverseCell))-originX;
        float row=std::floor(product(y,inverseCell))-originY;
        if(!(col>=0 && col<columns && row>=0 && row<rows))return {};
        auto cell=std::size_t(row)*columns+unsigned(col);
        std::optional<int> result;
        for(unsigned i=starts[cell];i<starts[cell+1];++i){
            const auto& p=patches[indices[i]];
            if(x<p.left || x>p.right || y<p.top || y>p.bottom)continue;
            float dx=truncateFloat(double(x)-p.x),dy=truncateFloat(double(y)-p.y);
            auto u=std::floor((truncateFloat(double(product(dx,p.c))+product(dy,p.s)))*samplesPerUnit)-p.u;
            auto v=std::floor((truncateFloat(double(product(dy,p.c))-product(dx,p.s)))*(p.mirrored?-samplesPerUnit:samplesPerUnit))-p.v;
            if(!(u>=0 && u<p.width && v>=0 && v<p.height))continue;
            int h=p.z+heights[p.first+unsigned(v)*p.width+unsigned(u)];
            if(!result || h>*result)result=h;
        }
        return result;
    }
};
}
