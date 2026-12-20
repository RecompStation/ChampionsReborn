#pragma once
#include "scene.hpp"
#include <cstring>
namespace engine::render::gpu {
constexpr unsigned vertexLimit=3*262144, wordLimit=16u<<20;
struct Vtx {
    float x,y,z,w,u,v;
    unsigned color,texture;
};
static_assert(sizeof(Vtx)==32);
enum class Blend { opaque, cutout, alpha, additive };
enum class Depth { reverseWrite, reverseRead, alwaysRead };
enum class Layer { backdrop, surface, translucent, glow, foreground };
struct State { Blend blend; Depth depth; };
constexpr State state(Layer layer,bool mask=false){
    switch(layer){
        case Layer::surface:return {mask?Blend::cutout:Blend::opaque,Depth::reverseWrite};
        case Layer::translucent:return {Blend::alpha,Depth::reverseRead};
        case Layer::glow:return {Blend::additive,Depth::reverseRead};
        default:return {Blend::alpha,Depth::alwaysRead};
    }
}
// Contiguous box-filtered levels follow the base image. Limit both the
// extra atlas space and the CPU work for unusually large replacements.
inline void terrainMips(std::vector<unsigned>& words,unsigned base){
    if(base>=words.size())return;
    auto w=words[base]&65535u,h=words[base]>>16;
    if(w<2 || h<2 || w*h>262144 || words.size()!=base+1+w*h ||
       words.size()+w*h/3+1>wordLimit/2)return;
    words[base]|=0x80000000u;
    unsigned first=base+1;
    while(w>=2 && h>=2){
        auto dst=unsigned(words.size());
        words.resize(dst+(w/2)*(h/2));
        for(unsigned y=0;y<h/2;y++)for(unsigned x=0;x<w/2;x++){
            unsigned i=first+2*(y*w+x);
            auto avg=[&](unsigned shift){
                auto v=[&](unsigned k){return (words[k]>>shift)&0xff00ffu;};
                return ((v(i)+v(i+1)+v(i+w)+v(i+w+1)+0x20002u)>>2)&0xff00ffu;
            };
            words[dst+y*(w/2)+x]=avg(0)|(avg(8)<<8);
        }
        first=dst;w/=2;h/=2;
    }
}
// One material word, followed by two signed tangent slopes per texel.
struct Finish {
    unsigned roughness=196,specular=65,metallic=0,strength=120;
    unsigned pack()const{
        return std::min(255u,roughness)|(std::min(255u,specular)<<8)|
               (std::min(255u,metallic)<<16)|(std::min(255u,strength)<<24);
    }
};
inline std::vector<unsigned> slopes(const auto& image){
    unsigned w=image.w,h=image.h;
    if(w<4 || h<4 || w>512 || h>512 || image.rgba.size()!=w*h)return {};
    std::vector<unsigned> map((w*h+1)/2);
    auto luminance=[&](unsigned i){
        auto p=image.rgba[i];
        return (int(p[0])*54+int(p[1])*183+int(p[2])*19)>>8;
    };
    // Clamp the derivative of painted edges to limit false relief.
    auto encode=[](int d){return unsigned(std::clamp(d*2,-96,96))&255;};
    for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
        unsigned i=y*w+x;
        int dx=luminance(x?i-1:i)-luminance(x+1<w?i+1:i);
        int dy=luminance(y?i-w:i)-luminance(y+1<h?i+w:i);
        map[i/2]|=(encode(dx)|(encode(dy)<<8))<<((i%2)*16);
    }
    return map;
}
inline bool attachDetail(std::vector<unsigned>& atlas,unsigned base,Finish finish,std::span<const unsigned> data){
    if(base>=atlas.size() || (atlas[base]&0x40000000u))return false;
    const auto n=(atlas[base]&65535u)*((atlas[base]>>16)&16383u);
    if(!n || base+1+n>atlas.size() || (!data.empty() && data.size()!=(n+1)/2) ||
       atlas.size()+1+data.size()>wordLimit/2)return false;
    if(data.empty())finish.strength=0;
    else if(!finish.strength)return false;
    atlas[base]|=0x40000000u;
    auto at=atlas.insert(atlas.begin()+base+1+n,finish.pack());
    atlas.insert(at+1,data.begin(),data.end());
    return true;
}
enum Effect : unsigned { detail=1u<<26, surfaces=1u<<27, gpuShadows=262144, worldLighting=2,colourBoost=8,ao=64,bloom=128,haze=256,dynamicLight=2048,shadows=4096,reflection=8192,mist=16384,economy=32768 };
struct Surface {
    Layer layer=Layer::surface;
    // A low-pass cutout writes depth directly, without a translucent edge pass.
    enum class Coverage { solid, high, low, belowReference };
    static constexpr unsigned highAlphaCutout=0x80000000u;
    static constexpr unsigned singlePass=0x40000000u;
    static constexpr unsigned lowAlphaCutout=0x04000000u;
    // Reference supplied in the vertex alpha byte instead of modulating opacity.
    static constexpr unsigned alphaReference=lowAlphaCutout|singlePass;
    static constexpr unsigned coverage(Coverage mode){
        switch(mode){
            case Coverage::high:return highAlphaCutout;
            case Coverage::low:return lowAlphaCutout;
            case Coverage::belowReference:return alphaReference;
            default:return 0;
        }
    }
    static constexpr bool needsEdge(unsigned binding){
        return (binding&(highAlphaCutout|singlePass))==highAlphaCutout;
    }
    bool mask{},lit{},glossy{},keepLowAlpha{};
    Finish finish{};
    unsigned bind(unsigned offset)const{
        auto mode=state(layer,mask).blend!=Blend::cutout?Coverage::solid:
                  keepLowAlpha?Coverage::low:Coverage::high;
        return offset|coverage(mode)
                     |(lit?0x10000000u:0u)|(glossy?0x08000000u:0u);
    }
};
// Ranges are vertex offsets. Preserve producer order within each pass.
// Backdrop is stored after glow but executed first, foreground after post.
struct Batch {
    const std::vector<Vtx>& vertices;
    const std::vector<unsigned>& texels;
    unsigned interfaceStart,glowStart,panelStart,foreground;
    unsigned flags{};
    float scale{},bias{};
    unsigned hazeTint{};
    std::array<unsigned,16> extension{};
    bool valid()const{
        return !vertices.empty() && vertices.size()<=vertexLimit && !texels.empty() &&
            texels.size()<=wordLimit && interfaceStart<=glowStart && glowStart<=panelStart &&
            panelStart<=foreground && foreground<=vertices.size() &&
            !(vertices.size()%3 || interfaceStart%3 || glowStart%3 || panelStart%3 || foreground%3);
    }
};
// Match complete pages, including disjoint unchanged regions after a
// changing palette. Merge neighbouring writes and bound driver calls.
template<class T> struct BufferMirror {
    static constexpr std::size_t page=16384/sizeof(T);
    std::vector<T> prior;
    template<class Write> std::size_t sync(const std::vector<T>& words,Write write){
        const auto end=words.size(),common=std::min(prior.size(),end);
        prior.resize(end);
        std::size_t start=end,sent=0,writes=0;
        auto flush=[&](std::size_t limit){
            if(start>=limit)return;
            const auto count=limit-start;
            write(start,count);
            std::memcpy(prior.data()+start,words.data()+start,count*sizeof(T));
            sent+=count;++writes;start=end;
        };
        for(std::size_t i=0;i<end;i+=page){
            auto n=std::min(page,end-i);
            if(i+n<=common && !std::memcmp(prior.data()+i,words.data()+i,n*sizeof(T))){
                flush(i);
            }else if(start==end){
                start=i;
                if(writes==31 || i>=common)break;
            }
        }
        flush(end);
        return end-sent;
    }
};
using PageMirror=BufferMirror<unsigned>;
template<class Normal> struct Streams {
using Influence=engine::render::WeightedVertex<Normal>;
using Rig=engine::render::EvaluatedPose;
using Geometry=engine::render::IndexedMesh<Influence>;
struct Instance {
    std::shared_ptr<const Geometry> mesh;
    std::shared_ptr<const Rig> pose;
};
struct SceneQueue {
    struct Component {Instance model;unsigned first;};
    std::vector<Component> elements;
    void submit(const Instance& model,unsigned first,unsigned end){
        if(!model.mesh || !model.pose || first>=end || first%3 || end%3 ||
           model.mesh->indices.size()!=end-first)return;
        elements.push_back({model,first});
    }
};
// Immutable triangle data is resident across frames. Hold a strong reference
// for each key so unloading an archive can never alias a reused address.
struct Residency {
    struct Vertex {std::array<float,4> point;unsigned joints,weights,pad[2];};
    static_assert(sizeof(Vertex)==32);
    struct Page {std::shared_ptr<const Geometry> owner;unsigned offset,bones;};
    std::unordered_map<const Geometry*,Page> pages;
    std::vector<Vertex> stream;
    struct Range {unsigned first,count,instances,start;};
    std::vector<Range> draws;
    using Word=std::array<unsigned,4>;
    std::vector<Word> data;
    unsigned uploaded{},instanceCount{};
    void reset(){stream.clear();pages.clear();uploaded=0;}
    void plan(const SceneQueue& queue,unsigned stop,auto convert){
        draws.clear();data.clear();instanceCount=0;
        if(!stop)return;
        unsigned cursor=0;
        if(stream.size()+stop>2*1024*1024)reset();
        std::unordered_map<const Rig*,unsigned> palettes;
        const Geometry* previousMesh=nullptr;
        std::vector<std::vector<Word>> records;
        auto ordinary=[&](unsigned end){
            if(end>cursor){
                draws.push_back({cursor,end-cursor,1,0});
                previousMesh=nullptr;
            }
        };
        for(auto& item:queue.elements){
            auto& mesh=item.model.mesh;
            const auto& rig=item.model.pose;
            if(!mesh || !rig || mesh->indices.empty() || mesh->indices.size()>stop)continue;
            if(!palettes.contains(rig.get()) && !rig->valid())continue;
            auto count=unsigned(mesh->indices.size());
            if(item.first%3 || count%3 || item.first<cursor || item.first>=stop || count>stop-item.first)continue;
            // A cached mesh can return with a shorter palette. Never read
            // through that palette into the following instance's matrices.
            unsigned bones=0;
            if(auto it=pages.find(mesh.get());it!=pages.end())bones=it->second.bones;
            else for(auto slot:mesh->indices){
                if(slot>=mesh->points.size()){bones=65;break;}
                auto& vertex=mesh->points[slot];
                if(!vertex.accepts(64) || !std::all_of(vertex.point.begin(),vertex.point.end(),
                   [](float v){return std::isfinite(v);})){bones=65;break;}
                for(unsigned s=0;s<32;s+=8)if((vertex.weights>>s)&255)
                    bones=std::max(bones,1u+((vertex.joints>>s)&255u));
            }
            if(bones>rig->count)continue; // retain the ordinary CPU-projected triangles
            ordinary(item.first);
            cursor=item.first+count;
            auto [page,add]=pages.try_emplace(mesh.get(),Page{mesh,unsigned(stream.size()),bones});
            if(add)for(unsigned slot:mesh->indices){
                auto& p=mesh->points[slot];
                stream.push_back({p.point,p.joints,p.weights,{}});
            }
            auto [pose,fresh]=palettes.try_emplace(item.model.pose.get(),unsigned(data.size()));
            if(fresh)for(auto& m:item.model.pose->bones)for(unsigned j=0;j<16;j+=4){
                auto row=convert(m+j);
                data.push_back(std::bit_cast<Word>(row));
            }
            // Instance adjacent submissions only. A-B-A must stay in that
            // order when A and B touch the same reverse-depth sample.
            if(previousMesh!=mesh.get()){
                previousMesh=mesh.get();
                records.resize(draws.size()+1);
                draws.push_back({page->second.offset,count,0,1});
            }
            records.back().push_back({pose->second,item.first,page->second.offset,count});
        }
        ordinary(stop);
        for(unsigned i=0;i<draws.size();++i)if(draws[i].start){
            draws[i].start=unsigned(data.size());
            draws[i].instances=unsigned(records[i].size());
            instanceCount+=draws[i].instances;
            data.insert(data.end(),records[i].begin(),records[i].end());
        }
    }
};
};
}
