#pragma once
#include "material.hpp"
#include <bit>
#include <vector>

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
    bool accepts(unsigned count)const{
        for(unsigned shift=0;shift<32;shift+=8)
            if(((weights>>shift)&255) && ((joints>>shift)&255)>=count)return false;
        return weights!=0;
    }
    bool project(const float (&bones)[64][16],Four& clip,Four& direction)const{
        return evaluate([&](unsigned i){return bones[i];},clip,direction);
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
    template<class Bone> bool evaluate(Bone bone,Four& clip,Four& direction,unsigned forward=3)const{
        clip={};direction={};
        for(unsigned shift=0;shift<32;shift+=8){
            unsigned weight=(weights>>shift)&255;
            if(!weight)continue;
            unsigned id=(joints>>shift)&255;
            if(id>=64)return false;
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
    template<class Encode> bool seal(Encode encode){
        identity=0;
        if(points.empty() || indices.empty() || texels.size()!=points.size() || indices.size()%3)return false;
        ContentKey key;
        key.add(unsigned(points.size()));
        for(unsigned i=0;i<points.size();++i){
            if(!std::isfinite(texels[i].u) || !std::isfinite(texels[i].v))return false;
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
