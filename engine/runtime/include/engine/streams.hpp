#pragma once
#include "scene.hpp"
#include "ranges.hpp"
#include <bit>
#include <cstring>
#include <unordered_map>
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
// Finish and emission words, followed by two signed tangent slopes per texel.
struct Finish {
    unsigned roughness=196,specular=65,metallic=0,strength=120;
    unsigned emission=0; // albedo-scaled self illumination, 0..255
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
    // Sobel gradients suppress isolated high-frequency texture noise.
    // Limit contrast at painted boundaries instead of turning ink into ridges.
    for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
        unsigned i=y*w+x;
        int left=x?1:0,right=x+1<w?1:0,up=y?w:0,down=y+1<h?w:0;
        auto gx=[&](unsigned j){return luminance(j-left)-luminance(j+right);};
        auto gy=[&](unsigned j){return luminance(j-up)-luminance(j+down);};
        auto limit=[](int v){return v*64/(64+std::abs(v));};
        int dx=limit((gx(i-up)+2*gx(i)+gx(i+down))/4);
        int dy=limit((gy(i-left)+2*gy(i)+gy(i+right))/4);
        map[i/2]|=(encode(dx)|(encode(dy)<<8))<<((i%2)*16);
    }
    return map;
}
inline bool attachDetail(std::vector<unsigned>& atlas,unsigned base,Finish finish,std::span<const unsigned> data){
    if(base>=atlas.size() || (atlas[base]&0x40000000u))return false;
    const auto n=(atlas[base]&65535u)*((atlas[base]>>16)&16383u);
    if(!n || base+1+n>atlas.size() || (!data.empty() && data.size()!=(n+1)/2) ||
       atlas.size()+2+data.size()>wordLimit/2)return false;
    if(data.empty())finish.strength=0;
    else if(!finish.strength)return false;
    atlas[base]|=0x40000000u;
    auto at=atlas.insert(atlas.begin()+base+1+n,finish.pack());
    at=atlas.insert(at+1,std::min(finish.emission,255u));
    atlas.insert(at+1,data.begin(),data.end());
    return true;
}
enum Effect : unsigned { spatialAA=16, water=1u<<30, detail=1u<<26, surfaces=1u<<27, gpuShadows=262144, worldLighting=2,colourBoost=8,ao=64,bloom=128,haze=256,dynamicLight=2048,shadows=4096,reflection=8192,mist=16384,economy=32768 };
struct Surface {
    Layer layer=Layer::surface;
    // A low-pass cutout writes depth directly, without a translucent edge pass.
    enum class Coverage { solid, high, low, belowReference };
    static constexpr unsigned vertexOpacity=0x40000000u; // RGB-only ripple maps
    static constexpr unsigned ripple=0x02000000u; // translucent pass only
    // In the ripple pass only, keep the authored colour and opacity
    // instead of applying water transmission, foam or environment lighting.
    static constexpr unsigned unlitRipple=ripple|vertexOpacity|0x04000000u;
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
using AtlasOffsets=std::unordered_map<std::uint64_t,unsigned>;
struct Batch {
    const std::vector<Vtx>& vertices;
    const std::vector<unsigned>& texels;
    unsigned interfaceStart,glowStart,panelStart,foreground;
    unsigned flags{};
    float scale{},bias{};
    unsigned hazeTint{};
    std::array<unsigned,16> extension{};
    const AtlasOffsets* offsets{};
    float presentationGain=1;
    unsigned backgroundRGB{}; // Low byte red, then green and blue.
    unsigned tone=1; // Saturation in bits 0-2, contrast in bits 3-5.
    bool valid()const{
        return !vertices.empty() && vertices.size()<=vertexLimit && !texels.empty() &&
            texels.size()<=wordLimit && interfaceStart<=glowStart && glowStart<=panelStart &&
            panelStart<=foreground && foreground<=vertices.size() &&
            !(vertices.size()%3 || interfaceStart%3 || glowStart%3 || panelStart%3 || foreground%3);
    }
};
// Match complete pages, trimming matching edges of each dirty run. Merge
// neighbouring writes and bound driver calls, even for fragmented updates.
template<class T> struct BufferMirror {
    static constexpr std::size_t page=16384/sizeof(T);
    static constexpr std::size_t maxWrites=32;
    std::vector<T> prior;
    struct Change {std::uint16_t first,end;};
    std::vector<Change> dirty;
    // Compare bytes, including signed zero and the exact texture/colour bits.
    // Never trim into an uninitialised tail after growing or replacing a buffer.
    static Change changes(const T* a,const T* b,std::size_t n,std::size_t known){
        auto same=[&](std::size_t at,std::size_t length){
            return !std::memcmp(a+at,b+at,length*sizeof(T));
        };
        if(!known || same(0,known))
            return {std::uint16_t(known),std::uint16_t(n)};
        std::size_t first=0,last=n;
        // Dense motion typically changes both ends. Only scan inwards when
        // the boundary element matches, in cache-sized chunks then elements.
        constexpr auto chunk=std::max<std::size_t>(1,256/sizeof(T));
        if(same(0,1)){
            while(first+chunk<=known && same(first,chunk))first+=chunk;
            while(first+1<known && same(first,1))++first;
        }
        if(known==n && same(n-1,1)){
            while(last-first>chunk && same(last-chunk,chunk))last-=chunk;
            while(last-first>1 && same(last-1,1))--last;
        }
        return {std::uint16_t(first),std::uint16_t(last)};
    }
    template<class Write> std::size_t sync(const std::vector<T>& words,Write write){
        return sync(words,write,[]{});
    }
    // Run an independent foreground transfer once, before the first
    // write. Workers only inspect this mirror and its immutable input.
    template<class Write,class Transfer>
    std::size_t sync(const std::vector<T>& words,Write write,Transfer transfer){
        const auto end=words.size(),common=std::min(prior.size(),end);
        prior.resize(end);
        // Compare and refresh disjoint host pages in parallel. Only the
        // submitting thread issues device writes, in the original order.
        const bool parallel=end>=256*page && common>=128*page;
        auto compare=[&](std::size_t i){
            auto n=std::min(page,end-i);
            return changes(prior.data()+i,words.data()+i,n,i<common?std::min(n,common-i):0);
        };
        if(parallel){
            dirty.resize((end+page-1)/page);
            sharedRanges().overlap(dirty.size(),[&](std::size_t p) noexcept {
                const auto i=p*page;
                auto span=compare(i);
                dirty[p]=span;
                if(span.first<span.end)std::memcpy(prior.data()+i+span.first,
                    words.data()+i+span.first,(span.end-span.first)*sizeof(T));
            },transfer,16);
        }else transfer();
        std::size_t start=end,limit=0,sent=0,writes=0;
        auto flush=[&]{
            if(start>=limit)return;
            const auto count=limit-start;
            write(start,count);
            if(!parallel)std::memcpy(prior.data()+start,words.data()+start,count*sizeof(T));
            sent+=count;++writes;start=end;
        };
        for(std::size_t i=0;i<end;i+=page){
            if(i>=common){
                if(start==end)start=i;
                limit=end;
                break;
            }
            auto span=parallel?dirty[i/page]:compare(i);
            if(span.first==span.end){
                if(writes+1<maxWrites)flush();
            }else{
                if(start==end)start=i+span.first;
                limit=i+span.end;
            }
        }
        flush();
        return end-sent;
    }
};
using PageMirror=BufferMirror<unsigned>;

// Each block has one packed pair of 16-bit indices per vertex, then
// 16-byte records. Position and surface attributes repeat independently.
// Index zero keeps that half of the previous GPU vertex untouched.
struct VertexUpdates {
    static constexpr unsigned block=8192,stride=9*block;
    static constexpr unsigned limit=(vertexLimit+block-1)/block;
    std::vector<unsigned> words;
    std::array<unsigned,limit> lengths{};
    std::size_t pack(const std::vector<Vtx>& src,std::vector<Vtx>& prior){
        const auto common=std::min(src.size(),prior.size());
        const auto blocks=(src.size()+block-1)/block;
        if(blocks>limit)return 0;
        if(words.size()<blocks*stride)words.resize(blocks*stride);
        prior.resize(src.size());
        sharedRanges().run(blocks,[&](std::size_t b) noexcept {
            const auto start=b*block;
            auto n=std::min<std::size_t>(block,src.size()-start);
            auto* out=words.data()+b*stride;
            auto* current=src.data()+start;
            auto* old=prior.data()+start;
            if(start+n<=common && !std::memcmp(current,old,n*sizeof(Vtx))){
                lengths[b]=0;
                return;
            }
            unsigned used=0;
            std::uint16_t table[1024]{};
            auto store=[&](const unsigned char* bytes)->unsigned {
                unsigned key;
                std::memcpy(&key,bytes,4);
                unsigned second;
                std::memcpy(&second,bytes+4,4);
                auto& slot=table[((key^std::rotl(second,13))*2654435761u)>>22];
                auto* data=out+block;
                if(slot && !std::memcmp(data+4*(slot-1),bytes,16))return slot;
                std::memcpy(data+4*used,bytes,16);
                slot=std::uint16_t(++used);
                return used;
            };
            for(unsigned i=0;i<n;++i){
                auto* p=reinterpret_cast<const unsigned char*>(current+i);
                auto* q=reinterpret_cast<const unsigned char*>(old+i);
                bool fresh=start+i>=common;
                unsigned pos=fresh || std::memcmp(p,q,16)?store(p):0;
                unsigned attr=fresh || std::memcmp(p+16,q+16,16)?store(p+16):0;
                out[i]=pos|(attr<<16);
            }
            std::memcpy(old,current,n*sizeof(Vtx));
            lengths[b]=block+used*4;
        },1);
        return blocks;
    }
};

// Material order changes can shift many megabytes of otherwise identical
// data. Keys only suggest a source. Verify every word, including mip levels
// and surface parameters, before borrowing it from the last GPU atlas.
struct AtlasReuse {
    struct Span {unsigned from,to,count;};
    AtlasOffsets previous;
    std::vector<std::pair<unsigned,std::uint64_t>> sorted;
    std::vector<Span> copies;
    std::vector<unsigned> sources;
    std::vector<unsigned char> identical;
    std::size_t plan(const AtlasOffsets& offsets,const std::vector<unsigned>& old,
                     const std::vector<unsigned>& words){
        copies.clear();
        if(previous.empty() || offsets.size()>2048 || words.size()<262144)return 0;
        sorted.clear();
        bool shifted=false;
        for(auto [key,at]:offsets){
            if(at>=words.size())return 0;
            if(auto it=previous.find(key);it!=previous.end() && it->second!=at)shifted=true;
            sorted.emplace_back(at,key);
        }
        if(!shifted)return 0;
        std::sort(sorted.begin(),sorted.end());
        auto length=[&](unsigned i){
            return (i+1<sorted.size()?sorted[i+1].first:unsigned(words.size()))-sorted[i].first;
        };
        sources.resize(sorted.size());
        identical.resize(sorted.size());
        unsigned potential=0;
        for(unsigned i=0;i<sorted.size();i++){
            auto [to,key]=sorted[i];
            auto it=previous.find(key);
            sources[i]=it==previous.end()?~0u:it->second;
            if(it!=previous.end() && it->second!=to)potential+=length(i);
        }
        if(potential<131072)return 0;
        auto compare=[&](std::size_t i) noexcept {
            auto from=sources[i],n=length(unsigned(i));
            identical[i]=n && from<=old.size() && n<=old.size()-from &&
                !std::memcmp(old.data()+from,words.data()+sorted[i].first,n*sizeof(unsigned));
        };
        if(words.size()>=1048576)sharedRanges().run(sorted.size(),compare,4);
        else for(unsigned i=0;i<sorted.size();i++)compare(i);
        unsigned moved=0,total=0;
        for(unsigned i=0;i<sorted.size();i++){
            if(!identical[i])continue;
            unsigned to=sorted[i].first,from=sources[i],n=length(i);
            if(from!=to)moved+=n;
            total+=n;
            if(!copies.empty() && copies.back().from+copies.back().count==from &&
               copies.back().to+copies.back().count==to)copies.back().count+=n;
            else copies.push_back({from,to,n});
        }
        // Small changes are cheaper through the ordinary page mirror.
        if(moved<131072 || copies.size()>128){copies.clear();return 0;}
        return total;
    }
};
template<class Normal> struct Streams {
using Influence=engine::render::WeightedVertex<Normal>;
using Rig=engine::render::EvaluatedPose;
using Geometry=engine::render::IndexedMesh<Influence>;
struct Instance {
    std::shared_ptr<const Geometry> mesh;
    std::shared_ptr<const Rig> pose;
};
struct SceneQueue {
    struct Component {Instance model;unsigned first;bool curved;};
    std::vector<Component> elements;
    void submit(const Instance& model,unsigned first,unsigned end,bool curved=false){
        if(!model.mesh || !model.pose || first>=end || first%3 || end%3 ||
           model.mesh->indices.size()!=end-first)return;
        elements.push_back({model,first,curved});
    }
};
// Immutable triangle data is resident across frames. Hold a strong reference
// for each key so unloading an archive can never alias a reused address.
struct Residency {
    struct Vertex {std::array<float,4> point;unsigned joints,weights,normalXY,normalZ;};
    static_assert(sizeof(Vertex)==32);
    // Preserve split vertex normals (including authored creases) without
    // increasing the resident vertex stride. Zero selects geometric shading.
    static Vertex residentVertex(const Influence& p){
        Vertex v{p.point,p.joints,p.weights,0,0};
        const auto& n=p.normal;
        const float len=std::sqrt(n.x*n.x+n.y*n.y+n.z*n.z);
        if(len>1e-8f && std::isfinite(len)){
            auto pack=[&](float x){return unsigned(std::lround(x/len*32767.f))&65535u;};
            v.normalXY=pack(n.x)|(pack(n.y)<<16);
            v.normalZ=pack(n.z);
        }
        return v;
    }
    struct Page {std::shared_ptr<const Geometry> owner;unsigned offset,bones;};
    std::unordered_map<const Geometry*,Page> pages;
    std::vector<Vertex> stream;
    struct Range {unsigned first,count,instances,start;};
    std::vector<Range> draws;
    using Word=std::array<unsigned,4>;
    std::vector<Word> data;
    // Flat scratch in submission order. Retain capacity across frames,
    // never scene owners or pointers into the producer's storage.
    std::vector<Word> records;
    unsigned uploaded{},instanceCount{};
    void reset(){
        stream.clear();pages.clear();uploaded=0;
        for(auto& cache:topologies)cache.pages.clear();
    }
    // Match across strips of the same pose, ignoring UV splits. A boundary,
    // hard seam or non-manifold edge stays linear on both sides.
    struct Patch {unsigned record,draw;};
    std::vector<Patch> patches;
    // Small per-frame palette list. Repeated strips usually use the
    // immediately preceding pose. Retain storage but never own a rig.
    std::vector<std::pair<const Rig*,unsigned>> palettes;
    unsigned addedVertices{};
    // Pages never move before reset. Match the entire ordered sequence so
    // armour changes, culling and slot reuse cannot inherit another seam map.
    struct Topology {std::vector<unsigned> pages;std::vector<Word> masks;};
    std::array<Topology,16> topologies;
    unsigned nextTopology{};
    std::vector<unsigned> signature;
    const std::vector<Word>& patchMasks(unsigned begin,unsigned end,unsigned total){
        signature.clear();
        for(unsigned j=begin;j<end;j++)
            signature.push_back(records[patches[j].record][2]&0x7fffffffu);
        for(auto& cached:topologies)if(cached.pages==signature)return cached.masks;
        // Each endpoint includes the skin binding and authored normal.
        // Equal positions with different weights can separate in motion.
        struct Hash {
            size_t operator()(const Vertex& v)const{
                size_t h=0;
                for(auto n:std::bit_cast<std::array<unsigned,8>>(v))h=(h^n)*16777619u;
                return h;
            }
        };
        struct Equal {
            bool operator()(const Vertex& a,const Vertex& b)const{return !std::memcmp(&a,&b,sizeof a);}
        };
        std::unordered_map<Vertex,unsigned,Hash,Equal> ids;
        struct Edge {unsigned first,second,count;};
        std::unordered_map<std::uint64_t,Edge> edges;
        ids.reserve(total);edges.reserve(total);
        unsigned cursor=0;
        for(unsigned j=begin;j<end;j++){
            auto r=records[patches[j].record];
            unsigned src=r[2]&0x7fffffffu;
            for(unsigned i=0;i<r[3];i+=3){
                unsigned id[3];
                bool valid=true;
                for(unsigned k=0;k<3;k++){
                    auto& v=stream[src+i+k];
                    valid&=(v.normalXY|v.normalZ)!=0;
                    id[k]=ids.try_emplace(v,unsigned(ids.size())).first->second;
                }
                if(!valid || id[0]==id[1] || id[1]==id[2] || id[2]==id[0])continue;
                for(unsigned k=0;k<3;k++){
                    unsigned a=id[k],b=id[(k+1)%3];
                    auto& e=edges[(std::uint64_t(std::min(a,b))<<32)|std::max(a,b)];
                    if(!e.count)e.first=cursor+i+k;
                    else e.second=cursor+i+k;
                    ++e.count;
                }
            }
            cursor+=r[3];
        }
        std::vector<Word> masks((total+127)/128);
        unsigned paired=0;
        for(auto& [key,e]:edges)if(e.count==2){
            for(unsigned i:{e.first,e.second})masks[i/128][(i/32)%4]|=1u<<(i%32);
            ++paired;
        }
        auto& cached=topologies[nextTopology++%topologies.size()];
        cached.pages=signature;
        if(!paired)masks.clear();
        cached.masks=std::move(masks);
        return cached.masks;
    }
    void refine(std::span<const Vtx> vertices,unsigned quality){
        if(!quality || quality>3 || vertices.empty())return;
        // Group by palette, retaining deterministic submission order.
        auto byPose=[&](Patch a,Patch b){return records[a.record][0]<records[b.record][0];};
        if(!std::is_sorted(patches.begin(),patches.end(),byPose))
            std::stable_sort(patches.begin(),patches.end(),byPose);
        constexpr unsigned budget=240000;
        for(unsigned begin=0,end;begin<patches.size();begin=end){
            auto palette=records[patches[begin].record][0];
            unsigned total=0;
            float lo=2,hi=-2;
            bool safe=true;
            for(end=begin;end<patches.size();++end){
                auto r=records[patches[end].record];
                if(r[0]!=palette)break;
                total+=r[3];
                if(r[1]+r[3]>vertices.size()){safe=false;continue;}
                for(auto& v:vertices.subspan(r[1],r[3])){
                    if(!(v.w>0.001f) || !std::isfinite(v.y/v.w)){safe=false;break;}
                    lo=std::min(lo,v.y/v.w);hi=std::max(hi,v.y/v.w);
                }
            }
            // Fade in above 9% of the viewport. One tessellation rate for
            // the entire pose avoids cracks when two strips differ in size.
            float t=std::clamp((hi-lo-.18f)/.38f,0.f,1.f);
            // Cap the requested rate for smaller projections. The cubic
            // surface stays the same when only the sample density changes.
            unsigned rate=std::min(quality+1,t<.5f?2u:t<.85f?3u:4u);
            if(!safe || t<=0 || total>budget/3)continue;
            while(rate>1 && total*(rate*rate-1)>budget-addedVertices)--rate;
            if(rate<2)continue;
            const auto& masks=patchMasks(begin,end,total);
            if(masks.empty())continue;
            unsigned start=unsigned(data.size());
            data.insert(data.end(),masks.begin(),masks.end());
            unsigned cursor=0;
            for(unsigned j=begin;j<end;j++){
                auto patch=patches[j];
                auto& r=records[patch.record];
                r[0]=unsigned(data.size());
                data.push_back({palette,start,cursor,std::bit_cast<unsigned>(t*t*(3-2*t))});
                r[2]|=(rate-1)<<24;
                draws[patch.draw].count*=rate*rate;
                cursor+=r[3];
            }
            addedVertices+=total*(rate*rate-1);
        }
    }
    void plan(const SceneQueue& queue,unsigned stop,auto convert,bool sampled=false,
              std::span<const Vtx> vertices={},unsigned quality=0){
        patches.clear();palettes.clear();addedVertices=0;
        std::unordered_map<const Rig*,unsigned> overflow;
        draws.clear();data.clear();records.clear();instanceCount=0;
        if(!stop)return;
        unsigned cursor=0;
        if(stream.size()+stop>2*1024*1024)reset();
        const Geometry* previousMesh=nullptr;
        records.reserve(queue.elements.size());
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
            auto pose=std::find_if(palettes.rbegin(),palettes.rend(),
                [&](auto& p){return p.first==rig.get();});
            constexpr unsigned smallLimit=32;
            unsigned palette=unsigned(data.size());
            bool fresh=pose==palettes.rend();
            if(!fresh)palette=pose->second;
            else if(palettes.size()==smallLimit){
                if(auto it=overflow.find(rig.get());it!=overflow.end()){
                    fresh=false;
                    palette=it->second;
                }
            }
            if(fresh && !rig->valid())continue;
            auto count=unsigned(mesh->indices.size());
            if(item.first%3 || count%3 || item.first<cursor || item.first>=stop || count>stop-item.first)continue;
            // A cached mesh can return with a shorter palette. Never read
            // through that palette into the following instance's matrices.
            unsigned bones=0;
            auto page=pages.find(mesh.get());
            if(page!=pages.end())bones=page->second.bones;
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
            bool add=page==pages.end();
            if(add)page=pages.emplace(mesh.get(),Page{mesh,unsigned(stream.size()),bones}).first;
            if(add)for(unsigned slot:mesh->indices){
                auto& p=mesh->points[slot];
                stream.push_back(residentVertex(p));
            }
            if(fresh){
                if(palettes.size()<smallLimit)palettes.emplace_back(rig.get(),palette);
                else overflow.emplace(rig.get(),palette);
            }
            // The validation above covers every joint with nonzero weight.
            // Unused rows must not be converted or uploaded.
            if(fresh)for(unsigned bone=0;bone<rig->count;++bone)for(unsigned j=0;j<16;j+=4){
                auto row=convert(rig->bones[bone]+j);
                data.push_back(std::bit_cast<Word>(row));
            }
            // Instance adjacent submissions only. A-B-A must stay in that
            // order when A and B touch the same reverse-depth sample.
            bool curved=item.curved && quality && !vertices.empty();
            if(curved || previousMesh!=mesh.get()){
                previousMesh=mesh.get();
                draws.push_back({page->second.offset,count,0,1});
            }
            if(curved){
                patches.push_back({unsigned(records.size()),unsigned(draws.size()-1)});
                previousMesh=nullptr;
            }
            ++draws.back().instances;
            // The resident stream is bounded to 2M vertices. Flag the offset
            // when history provides positions but the pose still drives lighting.
            records.push_back({palette,item.first,page->second.offset|(sampled?0x80000000u:0u),count});
        }
        ordinary(stop);
        if(!patches.empty())refine(vertices,quality);
        for(auto& draw:draws)if(draw.start){
            draw.start=unsigned(data.size())+instanceCount;
            instanceCount+=draw.instances;
        }
        data.insert(data.end(),records.begin(),records.end());
    }
};
};
}
