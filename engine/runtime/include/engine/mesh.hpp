#pragma once
#include "material.hpp"
#include <algorithm>
#include <bit>
#include <vector>
#if defined(__SSE2__)
#include <emmintrin.h>
#endif

namespace engine::render {
// Hash decoded components, never pointers, archive locations or padding.
struct ContentKey {
    std::uint64_t value=14695981039346656037ull;
    void add(std::uint32_t word){value=(value^word)*1099511628211ull;}
    void scalar(float number){add(std::bit_cast<std::uint32_t>(number));}
    static std::uint64_t texture(Image image){
        ContentKey key;
        key.add(image.w);key.add(image.h);
        for(auto pixel:image.rgba)key.add(std::bit_cast<std::uint32_t>(pixel));
        return key.value;
    }
};

// A socket belongs to a skeleton, independent of item or character rules.
// Parent and local transforms are column-major, joint is row-major affine.
struct Socket {
    unsigned joint=~0u;
    float local[12]{};
    bool valid(unsigned count)const{
        if(joint>=count)return false;
        for(float value:local)if(!std::isfinite(value))return false;
        return true;
    }
    void compose(const float (&parent)[16],const float (&bone)[12],float (&target)[16])const{
        for(unsigned k=0;k<4;k++)for(unsigned a=0;a<4;a++){
            float v=k==3?parent[12+a]:0;
            for(unsigned j=0;j<3;j++){
                float component=k==3?bone[j*4+3]:0;
                for(unsigned l=0;l<3;l++)component+=bone[j*4+l]*local[3*k+l];
                v+=parent[j*4+a]*component;
            }
            target[k*4+a]=v;
        }
    }
};

// Final object-to-clip matrices, already evaluated by the pose producer.
// Fixed capacity matches the existing resident vertex format.
struct EvaluatedPose {
    alignas(16) float bones[64][16]{};
    unsigned count{};
    bool valid()const{
        if(!count || count>64)return false;
        for(unsigned i=0;i<count;++i)
            for(float v:bones[i])if(!std::isfinite(v))return false;
        return true;
    }
};

template<class Normal> struct WeightedVertex {
    using Four=std::array<float,4>;
    Four point{};
    unsigned joints{},weights{};
    Normal normal{};
    // Only nonzero influences address a joint. A weightless vertex cannot
    // be submitted with any of the supported palettes.
    unsigned requiredJoints()const{
        if(!weights)return ~0u;
        unsigned required=0;
        for(unsigned shift=0;shift<32;shift+=8)
            if((weights>>shift)&255)required=std::max(required,1+((joints>>shift)&255));
        return required;
    }
    bool accepts(unsigned count)const{
        for(unsigned shift=0;shift<32;shift+=8)
            if(((weights>>shift)&255) && ((joints>>shift)&255)>=count)return false;
        return weights!=0;
    }
    bool project(const float (&bones)[64][16],Four& clip,Four& direction)const{
        return evaluate([&](unsigned i){return bones[i];},clip,direction);
    }
    // Combine validation and projection so each packed influence is decoded
    // once. Decoding a raw packet above still permits zero weights.
    bool project(const EvaluatedPose& pose,Four& clip,Four& direction)const{
        return weights && evaluate([&](unsigned i){return pose.bones[i];},clip,direction,3,
                                   std::min(pose.count,64u));
    }
    bool rigid(const std::array<float,16>& matrix,Four& clip,Four& direction)const{
        if(matrix[3]==0 && matrix[7]==0 && matrix[11]==0){
            // Orthographic views have a constant W. Use the Z axis for lighting.
            if(!evaluate([&](unsigned){return matrix.data();},clip,direction,2))return false;
            direction[3]=direction[2];direction[2]=0;
            return true;
        }
        return evaluate([&](unsigned){return matrix.data();},clip,direction);
    }
private:
    template<class Bone> bool evaluate(Bone bone,Four& clip,Four& direction,unsigned forward=3,unsigned count=64)const{
#if defined(__SSE2__)
        // Vectorise over independent output components. Retain the disc's
        // joint order and per-component rounding, including the division
        // after weighting. Never square the high-range reverse depth lane
        // when computing perspective lighting.
        __m128 position=_mm_setzero_ps(),lighting=_mm_setzero_ps();
        const float n[]{normal.x,normal.y,normal.z};
        for(unsigned packed=weights,ids=joints;packed;packed>>=8,ids>>=8){
            if(!(packed&255))continue;
            unsigned id=ids&255;
            if(id>=count)return false;
            const auto* m=bone(id);
            const auto weight=_mm_set1_ps(float(packed&255));
            __m128 axis=_mm_setzero_ps(),scale=_mm_setzero_ps();
            for(unsigned j=0;j<4;j++){
                const auto row=_mm_loadu_ps(m+4*j);
                position=_mm_add_ps(position,_mm_mul_ps(row,_mm_mul_ps(_mm_set1_ps(point[j]),weight)));
                if(j<3){
                    // Duplicate the forward axis in the unused lane. This
                    // avoids a spurious divide by zero in flat projections.
                    const auto basis=forward==3?_mm_shuffle_ps(row,row,_MM_SHUFFLE(3,3,1,0))
                                               :_mm_shuffle_ps(row,row,_MM_SHUFFLE(2,2,1,0));
                    axis=_mm_add_ps(axis,_mm_mul_ps(_mm_set1_ps(n[j]),basis));
                    scale=_mm_add_ps(scale,_mm_mul_ps(basis,basis));
                }
            }
            if(_mm_movemask_ps(_mm_cmpgt_ps(scale,_mm_setzero_ps()))!=15)return false;
            lighting=_mm_add_ps(lighting,_mm_div_ps(_mm_mul_ps(axis,weight),_mm_sqrt_ps(scale)));
        }
        _mm_storeu_ps(clip.data(),position);
        _mm_storeu_ps(direction.data(),lighting);
        direction[forward==3?2:3]=0;
#else
        clip={};direction={};
        for(unsigned shift=0;shift<32;shift+=8){
            unsigned weight=(weights>>shift)&255;
            if(!weight)continue;
            unsigned id=(joints>>shift)&255;
            if(id>=count)return false;
            Four axis{},scale{},n{normal.x,normal.y,normal.z,0};
            for(unsigned j=0;j<4;j++){
                auto row=bone(id)+4*j;
                for(unsigned k=0;k<4;k++){
                    clip[k]+=row[k]*(point[j]*weight);
                    if(j<3 && (k<2 || k==forward)){
                        axis[k]+=n[j]*row[k];
                        scale[k]+=row[k]*row[k];
                    }
                }
            }
            for(unsigned k:{0u,1u,forward}){
                if(!(scale[k]>0))return false;
                direction[k]+=axis[k]*weight/std::sqrt(scale[k]);
            }
        }
#endif
        return true;
    }
};
template<class Vertex> struct IndexedMesh {
    struct Texel {float u,v;};
    std::vector<Vertex> points;
    std::vector<unsigned> indices;
    // Texel space preserves repeat coordinates across image variants.
    std::vector<Texel> texels;
    std::uint64_t identity{};
    unsigned requiredJoints{};
    template<class Encode> bool seal(Encode encode){
        identity=0;
        requiredJoints=0;
        if(points.empty() || indices.empty() || texels.size()!=points.size() || indices.size()%3)return false;
        ContentKey key;
        key.add(unsigned(points.size()));
        for(unsigned i=0;i<points.size();++i){
            if(!std::isfinite(texels[i].u) || !std::isfinite(texels[i].v))return false;
            if constexpr(requires { points[i].requiredJoints(); })
                requiredJoints=std::max(requiredJoints,points[i].requiredJoints());
            encode(key,points[i]);
            key.scalar(texels[i].u);key.scalar(texels[i].v);
        }
        for(auto index:indices){
            if(index>=points.size())return false;
            key.add(index);
        }
        identity=key.value?key.value:1;
        return true;
    }
};
}
