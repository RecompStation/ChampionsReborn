#pragma once
#include "streams.hpp"

namespace engine::render::gpu {
// The producer supplies the shadow/environment samples in light-space order.
// Basis vectors reconstruct the world from reverse depth in the fragment pass.
struct Lighting {
    using Triple=std::array<float,3>;
    struct Point {Triple position,color;float radius;bool shadow=false;};
    struct Sample {float depth;unsigned color;};
    float scale{},bias{};
    Triple eye{},right{},down{},forward{},sun{},focus{},origin{},x{},y{},z{},ambient{},direct{};
    std::vector<Point> points;
    unsigned side{};
    unsigned cascades=1;
    std::vector<Sample> samples;
    bool pack(std::vector<unsigned>& out,unsigned flags)const{
        return pack(out,flags,samples,[](Sample s){return s;});
    }
    template<bool parallel=false>
    bool pack(std::vector<unsigned>& out,unsigned flags,const auto& samples,auto convert)const{
        if(side>384 || samples.size()!=side*side || points.size()>16 || !out.empty())return false;
        out.resize(176+2*samples.size());
        auto put=[&](unsigned i,float v){out[i]=std::bit_cast<unsigned>(v);};
        auto vec=[&](unsigned i,Triple v){for(unsigned j=0;j<3;j++)put(i+j,v[j]);};
        out[0]=flags;out[1]=side;out[2]=unsigned(points.size());
        put(3,scale);put(4,bias);
        vec(5,eye);vec(8,right);vec(11,down);vec(14,forward);vec(17,sun);vec(20,focus);
        // Slots 42..46 are reserved for the directional atlas. Center on
        // the visible axis at subject depth, limited to half the near radius.
        const unsigned levels=std::clamp(cascades,1u,3u);
        out[42]=levels;out[43]=256u<<levels;
        Triple center=focus;
        if(levels>1){
            float distance=0;
            for(unsigned j=0;j<3;j++)distance+=(focus[j]-eye[j])*forward[j];
            if(distance>0 && std::isfinite(distance)){
                float length2=0;
                Triple offset{};
                for(unsigned j=0;j<3;j++){
                    offset[j]=eye[j]+distance*forward[j]-focus[j];
                    length2+=offset[j]*offset[j];
                }
                if(std::isfinite(length2)){
                    float fraction=96.f/std::max(96.f,std::sqrt(length2));
                    for(unsigned j=0;j<3;j++)center[j]+=offset[j]*fraction;
                }
            }
        }
        vec(44,center);
        vec(23,origin);vec(26,x);vec(29,y);vec(32,z);vec(35,ambient);vec(38,direct);
        for(unsigned i=0;i<points.size();i++){
            auto& p=points[i];unsigned k=48+8*i;
            // Ordered by producer priority. Only one downward cone per frame.
            if(!out[41] && p.shadow && p.radius>1 && std::isfinite(p.radius) &&
               (flags&dynamicLight) && (flags&gpuShadows) && !(flags&economy))out[41]=k;
            vec(k,p.position);put(k+3,1.f/std::max(.001f,p.radius*p.radius));vec(k+4,p.color);
        }
        // Only explicitly pure conversions can opt into disjoint worker writes.
        auto encode=[&](std::size_t i) noexcept(noexcept(convert(samples[i]))){
            auto s=convert(samples[i]);
            put(176+2*i,s.depth);
            out[177+2*i]=s.color;
        };
        if constexpr(parallel){
            if(samples.size()>=65536){
                sharedRanges().run(samples.size(),encode,4096);
                return true;
            }
        }
        for(std::size_t i=0;i<samples.size();++i)encode(i);
        return true;
    }
};

// Convert an immutable snapshot into owned GPU input. Texture views are
// borrowed only during conversion. Distances within a layer follow submission
// order, so the caller can supply painter order without a material sort.
template<class Normal> class Prepared {
    using Types=Streams<Normal>;
    using Vertex=typename Types::Influence;
    std::vector<Vtx> vertices;
    std::vector<unsigned> words;
    typename Types::SceneQueue queue;
    unsigned alpha{},glow{},rear{},front{},flags{};
    float scale{},bias{};
public:
    static std::unique_ptr<Prepared> compile(const Scene::Snapshot<Vertex>& snapshot,
            const MaterialBindings& assets,std::span<const Surface> surfaces,
            const Lighting& light={},unsigned flags=0){
        auto out=std::make_unique<Prepared>();
        out->flags=flags;out->scale=light.scale;out->bias=light.bias;
        auto& v=out->vertices;
        auto& atlas=out->words;
        if(!light.pack(atlas,flags))return {};
        std::unordered_map<std::uint64_t,unsigned> textures;
        for(auto layer:{Layer::surface,Layer::translucent,Layer::glow,Layer::backdrop,Layer::foreground}){
            for(auto& d:snapshot.draws){
                if(d.material>=surfaces.size() || !assets.resident(d.material))return {};
                auto s=surfaces[d.material];
                if(s.layer!=layer)continue;
                auto image=assets.image(d.material);
                // A shared albedo may have different finishes on two surfaces.
                std::uint64_t key=assets.materials[d.material].texture;
                if(flags&(detail|Effect::surfaces))key|=std::uint64_t(d.material)<<32;
                auto [addr,fresh]=textures.try_emplace(key,unsigned(atlas.size()));
                if(fresh){
                    if(image.w>65535 || image.h>16383 || atlas.size()+1+image.rgba.size()>wordLimit)return {};
                    atlas.push_back(image.w|(image.h<<16));
                    for(auto pixel:image.rgba)atlas.push_back(std::bit_cast<unsigned>(pixel));
                    if(s.lit && s.layer==Layer::surface && !s.mask && !assets.materials[d.material].cutout &&
                       (flags&(detail|Effect::surfaces))){
                        auto normals=(flags&detail)?slopes(image):std::vector<unsigned>{};
                        attachDetail(atlas,addr->second,s.finish,normals);
                    }
                }
                if(!d.mesh || d.mesh->points.size()!=d.mesh->texels.size())return {};
                auto& mesh=*d.mesh;
                if(mesh.indices.empty() || mesh.indices.size()%3 || v.size()+mesh.indices.size()>vertexLimit)return {};
                auto first=unsigned(v.size());
                std::vector<Vtx> points(mesh.points.size());
                s.mask|=assets.materials[d.material].cutout;
                if(!d.project([&](unsigned i,auto p,auto){
                    auto uv=mesh.texels[i];
                    points[i]={p[0],p[1],p[2],p[3],uv.u/image.w,uv.v/image.h,0x80808080u,s.bind(addr->second)};
                }))return {};
                for(auto index:mesh.indices){
                    if(index>=points.size())return {};
                    v.push_back(points[index]);
                }
                if(d.pose && layer==Layer::surface)out->queue.submit({d.mesh,d.pose},first,unsigned(v.size()),s.lit && !s.mask);
            }
            if(layer==Layer::surface)out->alpha=unsigned(v.size());
            if(layer==Layer::translucent)out->glow=unsigned(v.size());
            if(layer==Layer::glow)out->rear=unsigned(v.size());
            if(layer==Layer::backdrop)out->front=unsigned(v.size());
        }
        if(v.empty())return {};
        return out;
    }
    Batch plan(typename Types::Residency& cache,bool sampled=false,unsigned quality=0)const{
        cache.plan(queue,alpha,[](const float* m){return std::array<float,4>{m[0],m[1],m[2],m[3]};},sampled,vertices,quality);
        return {vertices,words,alpha,glow,rear,front,flags,scale,bias};
    }
};
}
