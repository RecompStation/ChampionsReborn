#pragma once
#include "render.hpp"
#include "engine/ranges.hpp"
#include <unordered_set>
#include <span>

namespace champions::lighting {
// A directional depth map shared by shadows and coarse reflection rays.
// One world unit per texel. Keep the light origin snapped as the camera moves.
struct Map {
    int side=384;
    bool economy=false;
    struct Sample {float z=-INFINITY; Vec color{};};
    std::vector<Sample> samples,lower;
    Transform basis;
    unsigned budget{};
    void orient(Vec center,Vec sun,bool low){
        economy=low;
        side=low?192:384;
        basis.z=sun.unit();
        basis.x=Vec{0,0,1}.cross(basis.z).unit();
        if(basis.x.dot(basis.x)<.5f)basis.x={1,0,0};
        basis.y=basis.z.cross(basis.x);
        basis.origin=basis.x*std::round(center.dot(basis.x))+basis.y*std::round(center.dot(basis.y));
    }
    void begin(Vec center,Vec sun,bool low=false){
        orient(center,sun,low);
        samples.assign(side*side,Sample{});
        lower.assign(low?0:side*side,Sample{});
        budget=side*side*12;
    }
    Vec project(Vec p)const{
        auto q=basis.inverseRigid(p);
        if(economy){q.x*=.5f;q.y*=.5f;}
        return q+Vec{side*.5f,side*.5f,0};
    }
    void cast(Vec a,Vec b,Vec c,Vec color,render::Image texture={},
              const Vertex* va=nullptr,const Vertex* vb=nullptr,const Vertex* vc=nullptr,bool cutout=false){
        a=project(a);b=project(b);c=project(c);
        auto bounds=coverage(a,b,c);
        if(bounds.cost && bounds.cost<=budget)
            raster(a,b,c,bounds,color,texture,va,vb,vc,cutout);
    }
    struct Coverage {
        unsigned cost;
        float det;
        std::uint16_t x0,x1,y0,y1;
    };
    Coverage coverage(Vec a,Vec b,Vec c)const noexcept{
        if(!a.finite() || !b.finite() || !c.finite())return {};
        auto edge=[this](float v){return std::uint16_t(std::clamp(v,0.f,float(side)));};
        auto x0=edge(std::min({a.x,b.x,c.x})),x1=edge(std::max({a.x,b.x,c.x})+1);
        auto y0=edge(std::min({a.y,b.y,c.y})),y1=edge(std::max({a.y,b.y,c.y})+1);
        if(x1<=x0 || y1<=y0)return {};
        Vec d=b-a,e=c-a;
        float det=d.x*e.y-d.y*e.x;
        if(!(std::abs(det)>.001f))return {};
        return {unsigned((x1-x0)*(y1-y0)),det,x0,x1,y0,y1};
    }
    void raster(Vec a,Vec b,Vec c,Coverage bounds,Vec color,render::Image texture,
                const Vertex* va,const Vertex* vb,const Vertex* vc,bool cutout){
        budget-=bounds.cost;
        rasterRows(a,b,c,bounds,color,texture,va,vb,vc,cutout);
    }
    void rasterRows(Vec a,Vec b,Vec c,Coverage bounds,Vec color,render::Image texture,
                    const Vertex* va,const Vertex* vb,const Vertex* vc,bool cutout){
        auto [cost,det,x0,x1,y0,y1]=bounds;
        Vec d=b-a,e=c-a;
        for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x){
            float u=x+.5f-a.x,v=y+.5f-a.y;
            float s=(u*e.y-v*e.x)/det,t=(d.x*v-d.y*u)/det;
            if(s<0 || t<0 || s+t>1)continue;
            float z=a.z+d.z*s+e.z*t;
            auto& pixel=samples[y*side+x];
            // Keep a second distinct surface for local lights and
            // reflections beneath bridges and overhangs.
            auto second=lower.empty()?nullptr:&lower[y*side+x];
            if(!(z>pixel.z) && (!second || !(z>second->z && z<pixel.z-1)))continue;
            Sample hit{z,color};
            if(texture.w && va && vb && vc){
                auto texel=texture.sample(va->u+s*(vb->u-va->u)+t*(vc->u-va->u),
                                          va->v+s*(vb->v-va->v)+t*(vc->v-va->v));
                // The terrain colour pass ignores palette alpha (often zero for solid ground).
                if(cutout && texel[3]<64)continue;
                hit.color={float(texel[0]),float(texel[1]),float(texel[2])};
            }
            if(z>pixel.z){
                if(second && z>pixel.z+1)*second=pixel;
                pixel=hit;
            }else if(second)*second=hit;
        }
    }
    float visibility(Vec p)const{
        auto q=project(p);
        if(!(q.x>=1 && q.y>=1 && q.x<side-1 && q.y<side-1))return 1;
        if(economy)return samples[int(q.y)*side+int(q.x)].z>q.z+3.f?0.f:1.f;
        // Integrate a two-texel box around the sample. Fractional edge
        // weights prevent a whole PCF row popping when an actor moves.
        float u=q.x-std::floor(q.x),v=q.y-std::floor(q.y);
        float wx[]={1-u,1,u},wy[]={1-v,1,v};
        float blocked=0;
        for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x)
            if(samples[(int(q.y)+y)*side+int(q.x)+x].z>q.z+2.f)blocked+=wx[x+1]*wy[y+1];
        return std::clamp(1-blocked*.25f,0.f,1.f);
    }
    // March toward a nearby emitter in light space. Only accept crossings
    // near a sampled surface. A roof above both points must not block them.
    float localVisibility(Vec p,Vec light)const{
        if(samples.empty())return 1;
        Vec a=project(p),d=project(light)-a;
        int steps=economy?4:10;
        for(int i=1;i<steps;i++){
            auto q=a+d*(float(i)/steps);
            if(!(q.x>=0 && q.y>=0 && q.x<side && q.y<side))continue;
            auto at=int(q.y)*side+int(q.x);
            auto blocked=[&](float z){return z>q.z+1.5f && z<q.z+5.f;};
            if(blocked(samples[at].z) || (!lower.empty() && blocked(lower[at].z)))return .35f;
        }
        return 1;
    }
    Vec reflect(Vec p,Vec ray,Vec horizon={62,65,74},Vec zenith={153,167,200})const{
        auto q=project(p);
        // Cover a texel per step on shallow rays. On steep rays test
        // the swept depth interval so thin surfaces cannot fall in a gap.
        auto delta=project(p+ray*(economy?36.f:48.f))-q;
        if(!delta.finite())return horizon;
        int steps=int(std::clamp(std::ceil(std::max(std::abs(delta.x),std::abs(delta.y))),
                                 economy?6.f:16.f,economy?12.f:48.f));
        auto step=delta*(1.f/steps);
        float tolerance=std::max(.8f,std::abs(step.z)*.5f);
        q=q+step*.5f;
        for(int i=0;i<steps;++i,q=q+step){
            if(!(q.x>=0 && q.x<side && q.y>=0 && q.y<side))break;
            auto at=int(q.y)*side+int(q.x);
            auto& sample=samples[at];
            bool upperHit=std::abs(q.z-sample.z)<=tolerance;
            bool lowerHit=!lower.empty() && std::abs(q.z-lower[at].z)<=tolerance;
            if(lowerHit && (!upperHit || step.z>0))return lower[at].color;
            if(upperHit)return sample.color;
        }
        return horizon+(zenith-horizon)*std::clamp(.5f+.5f*ray.z,0.f,1.f);
    }
};
struct Light {Vec position,color;float radius;bool shadow=false;};
// Some levels only describe their stationary lights through repeated
// additive emitters. Match world positions, independent of particle order.
struct StationaryLights {
    struct Candidate {Vec position;unsigned age;};
    std::array<Candidate,16> last{};
    unsigned count{},epoch{};
    std::uint64_t tick{},area{};
    void select(std::span<Light> sources,std::uint64_t zone,std::uint64_t frame,unsigned generation,Vec focus){
        if(area!=zone || epoch!=generation || frame!=tick+1)count=0;
        tick=frame;area=zone;epoch=generation;
        std::array<Candidate,16> next{};
        unsigned used=0;
        Light* best=nullptr;
        float distance=0;
        for(auto& light:sources){
            if(light.shadow){count=0;return;} // authored fixture has priority
            if(used==next.size() || light.radius<32 || light.color.x<48 ||
               light.color.x<light.color.z*1.4f || light.color.y<=light.color.z)continue;
            Candidate sample{light.position,1};
            for(unsigned i=0;i<count;i++){
                auto d=light.position-last[i].position;
                if(d.dot(d)<0.015625f){
                    sample={last[i].position,std::min(8u,last[i].age+1)};
                    break;
                }
            }
            next[used++]=sample;
            auto diff=focus-light.position;
            if(sample.age>=8 && (!best || diff.dot(diff)<distance)){
                best=&light;distance=diff.dot(diff);
            }
        }
        if(best)best->shadow=true;
        last=next;count=used;
    }
};
// Learn flame activity only from a sustained cluster. Isolated spell
// impacts must not turn a static prop into a switchable light.
struct Flame {
    unsigned warm{},quiet{};
    bool tracked{};
    float observe(bool burning,bool visible){
        if(visible){
            if(burning){
                quiet=0;
                if(warm<12)++warm;
                if(warm==12)tracked=true;
            }else{
                warm=0;
                if(quiet<48)++quiet;
            }
        }
        return tracked?std::clamp((48.f-quiet)/24.f,0.f,1.f):1.f;
    }
};
inline bool radiance(Vec c,float alpha,float radius,Vec& power){
    if(!c.finite() || !(alpha>0) || !std::isfinite(radius))return false;
    float peak=std::max({c.x,c.y,c.z}),low=std::min({c.x,c.y,c.z});
    if(peak<24)return false;
    // Neutral flashes must be bright and large. Reject dust and smoke.
    if(peak-low<12 && (peak<112 || alpha<.5f || radius<28))return false;
    power=c*(std::min(1.f,alpha)*.38f);
    return true;
}
struct Environment {
    Vec ambient{},direct{},direction{};
    bool valid()const{
        auto color=[](Vec c){return c.finite() && std::min({c.x,c.y,c.z})>=0 && std::max({c.x,c.y,c.z})<=255;};
        float length=direction.dot(direction);
        return color(ambient) && color(direct) && length>.25f && length<2;
    }
};
struct Frame {
    Environment sky{};
    Map map;
    Camera camera{};
    Vec sun{},focus{};
    float bias{},scale{};
    Light points[16]{};
    unsigned count=0;
    bool ready=false;
    // Static casters are independent of the gameplay visibility list. Reuse
    // the map until the light, nearby geometry or snapped light tile changes.
    Map terrain;
    Vec tileCenter{};
    std::unordered_set<Id> staticInstances;
    std::uint64_t revision=0;
    void build(const Scene& scene,float depthScale,float depthBias,Vec direction,bool needMap,bool low=false,
               const Scene* world=nullptr,std::span<const render::Image> images={},std::uint64_t version=0,Environment environment={},bool followView=false){
        count=0;
        camera=scene.camera;
        scale=depthScale;bias=depthBias;
        sky=environment.valid()?environment:Environment{};
        sun=sky.valid()?sky.direction.unit():direction.unit();
        ready=camera.valid() && scale>0 && sun.finite();
        if(!ready)return;
        focus=camera.pose.point({0,0,320});
        unsigned players=0;
        float heights=0;
        for(auto& node:scene.nodes)if(node.kind==Kind::player){
            if(!players)focus=node.local.origin;
            heights+=node.local.origin.z;
            ++players;
        }
        // In co-op slot zero can be remote. Anchor the map to the visible
        // ground so walking across a stationary view cannot drag its edge.
        if(followView && players>1){
            auto& pose=camera.pose;
            float depth=std::abs(pose.z.z)>.1f?(heights/players-pose.origin.z)/pose.z.z:0;
            focus=pose.point({0,0,depth>0 && depth<1024?depth:320.f});
        }
        map.economy=low;
        if(!needMap){
            if(!map.samples.empty() || revision){
                map=Map{};terrain=Map{};staticInstances.clear();revision=0;
            }
            map.orient(focus,sun,low);
            return;
        }
        if(world){
            Vec offset=focus-tileCenter;
            if(!revision || revision!=version || terrain.economy!=low ||
               offset.dot(offset)>32*32 ||
               terrain.basis.z.dot(sun)<.99999f){
                terrain.begin(focus,sun,low);
                revision=version;
                tileCenter=focus;
                staticInstances.clear();
                // Select in original order (including the shared coverage
                // budget), then own disjoint rows. Each pixel sees exactly
                // the same sequence of depth ties and second surfaces.
                struct Job { Vec a,b,c; Map::Coverage bounds; Id first,material; };
                constexpr unsigned rows=16;
                struct Scratch {
                    std::vector<Job> jobs;
                    std::array<std::vector<unsigned>,384/rows> bands;
                };
                static thread_local Scratch scratch;
                auto& jobs=scratch.jobs;
                auto& bands=scratch.bands;
                jobs.clear();
                for(auto& band:bands)band.clear();
                auto flush=[&]{
                    if(jobs.empty())return;
                    engine::sharedRanges().run(terrain.side/rows,[&](std::size_t band) noexcept {
                        unsigned lo=unsigned(band)*rows;
                        for(unsigned index:bands[band]){
                            auto& job=jobs[index];
                            auto bounds=job.bounds;
                            bounds.y0=std::max<unsigned>(lo,bounds.y0);
                            bounds.y1=std::min<unsigned>(lo+rows,bounds.y1);
                            auto idx=world->indices.data()+job.first;
                            terrain.rasterRows(job.a,job.b,job.c,bounds,{},images[job.material],
                                &world->vertices[idx[0]],&world->vertices[idx[1]],&world->vertices[idx[2]],false);
                        }
                    },1);
                    jobs.clear();
                    for(auto& band:bands)band.clear();
                };
                for(auto& m:world->meshes){
                    if(!terrain.budget)break;
                    if(m.material>=images.size() || !images[m.material].w)continue;
                    auto lo=m.bounds.lo-focus,hi=m.bounds.hi-focus;
                    if(lo.x>360 || lo.y>360 || lo.z>360 || hi.x< -360 || hi.y< -360 || hi.z< -360)continue;
                    if(m.instance)staticInstances.insert(m.instance);
                    for(Id j=m.first;j<m.first+m.count && terrain.budget;j+=3){
                        auto& a=world->vertices[world->indices[j]];
                        auto& b=world->vertices[world->indices[j+1]];
                        auto& c=world->vertices[world->indices[j+2]];
                        auto p=terrain.project(a.position),q=terrain.project(b.position),r=terrain.project(c.position);
                        auto bounds=terrain.coverage(p,q,r);
                        if(!bounds.cost || bounds.cost>terrain.budget)continue;
                        terrain.budget-=bounds.cost;
                        for(unsigned band=bounds.y0/rows;band*rows<bounds.y1;++band)
                            bands[band].push_back(unsigned(jobs.size()));
                        jobs.push_back({p,q,r,bounds,j,m.material});
                        if(jobs.size()==16384)flush();
                    }
                }
                flush();
            }
            // Copy the two independent depth layers concurrently. Dynamic
            // rasterization below still observes the original triangle order.
            if(!terrain.lower.empty()){
                map.side=terrain.side;
                map.basis=terrain.basis;
                map.economy=terrain.economy;
                map.lower.resize(terrain.lower.size());
                engine::sharedRanges().overlap(1,[&](std::size_t) noexcept {
                    std::copy(terrain.lower.begin(),terrain.lower.end(),map.lower.begin());
                },[&]{map.samples=terrain.samples;},1);
            }else map=terrain;
            map.budget=map.side*map.side*12;
        }else{
            revision=0;
            map.begin(focus,sun,low);
        }
        for(Id i=0;i<scene.nodes.size() && map.budget;++i){
            const auto& node=scene.nodes[i];
            if(node.mesh>=scene.meshes.size() || !node.enabled)continue;
            const auto& mesh=scene.meshes[node.mesh];
            if(world && mesh.instance && staticInstances.contains(mesh.instance))continue;
            Transform model;
            if(!scene.resolve(i,model))continue;
            for(Id j=mesh.first;j<mesh.first+mesh.count && map.budget;j+=3){
                auto& a=scene.vertices[scene.indices[j]];
                auto& b=scene.vertices[scene.indices[j+1]];
                auto& c=scene.vertices[scene.indices[j+2]];
                Vec rgb{float(a.color[0]),float(a.color[1]),float(a.color[2])};
                if(auto albedo=mesh.tint){
                    rgb.x*=float(albedo&15)/8;
                    rgb.y*=float((albedo>>4)&15)/8;
                    rgb.z*=float(albedo>>8)/8;
                }
                map.cast(model.point(a.position),model.point(b.position),model.point(c.position),rgb);
            }
        }
    }
    void add(Light light){
        if(!light.position.finite() || !light.color.finite() || !std::isfinite(light.radius) || !(light.radius>0))return;
        for(unsigned i=0;i<count;++i){
            auto delta=light.position-points[i].position;
            if(delta.dot(delta)<64)return;
        }
        if(count<16)points[count++]=light;
    }
    // Resolve overlapping emitters and prioritize the strongest nearby
    // sources independently of page allocation or particle creation order.
    void transient(Light light,unsigned fixed){
        if(!light.position.finite() || !light.color.finite() || !(light.radius>0) ||
           !std::isfinite(light.radius))return;
        auto score=[&](const Light& l){
            Vec d=l.position-focus;
            float reach=l.radius*l.radius;
            return std::max({l.color.x,l.color.y,l.color.z})*reach/(reach+d.dot(d));
        };
        float value=score(light);
        if(!(value>0))return;
        unsigned limit=map.economy?4:16;
        unsigned weakest=count;
        for(unsigned i=0;i<count;++i){
            Vec delta=light.position-points[i].position;
            if(delta.dot(delta)<64){
                if(i>=fixed && value>score(points[i]))points[i]=light;
                return;
            }
            if(i>=fixed && (weakest==count || score(points[i])<score(points[weakest])))weakest=i;
        }
        if(count<limit)points[count++]=light;
        else if(weakest<count && value>score(points[weakest]))points[weakest]=light;
    }
    Vec position(Vec pixel,float w,float h)const{
        return camera.unproject({(pixel.x+.03125f)/w-1,(pixel.y+.03125f)/h-1,scale/(pixel.z+.5f-bias)});
    }
    // Native actors supply homogeneous coordinates before fixed-point rounding.
    bool fromClip(const float (&clip)[4],float w,float h,Vec& result)const{
        if(!ready || !(clip[3]>.001f && w>0 && h>0))return false;
        float depth=clip[2]/clip[3]-bias;
        if(!(depth>0))return false;
        result=camera.unproject({clip[0]/(w*clip[3]),clip[1]/(h*clip[3]),scale/depth});
        return result.finite();
    }
    void shade(render::Triangle& t,float w,float h,bool glossy,bool lights,bool shadows,bool reflections,bool mist,
               const Vec* world=nullptr,bool water=false,int firstCorner=0)const{
        if(!ready)return;
        Vec p[3];
        for(int i=0;i<3;++i){
            p[i]=world?world[i]:position(t.p[i].screen,w,h);
            if(!p[i].finite())return;
        }
        auto normal=(p[1]-p[0]).cross(p[2]-p[0]).unit();
        if(!(normal.dot(normal)>.9f))return;
        Vec center=(p[0]+p[1]+p[2])*(1.f/3);
        auto view=(camera.pose.origin-center).unit();
        if(normal.dot(view)<0)normal=normal*(-1);
        float diffuse=std::max(0.f,normal.dot(sun));
        float specular=0;
        if(glossy && lights && diffuse>0)
            specular=std::pow(std::max(0.f,normal.dot((sun+view).unit())),24.f)*25;
        bool mapped=!map.samples.empty();
        Vec shine{};
        if(glossy && reflections && mapped){
            auto ray=normal*(2*normal.dot(view))-view;
            Vec horizon{62,65,74},zenith{153,167,200};
            if(sky.valid()){
                horizon=horizon*.5f+sky.ambient*.5f;
                zenith=zenith*.5f+(sky.ambient+sky.direct)*.35f;
            }
            shine=(map.reflect(center+normal*2,ray,horizon,zenith)-Vec{90,90,90})*(water?.14f+.55f*std::pow(1.f-std::clamp(normal.dot(view),0.f,1.f),5.f):.09f+.18f*(1-normal.dot(view)));
        }
        for(int i=firstCorner;i<3;++i){
            auto& col=t.p[i].color;
            float visibility=shadows && mapped?map.visibility(p[i]):1;
            float gain=(lights?.86f+.26f*diffuse:1.f)*(1-.32f*(1-visibility));
            // Retain baked vertex lighting and apply only a small chromatic correction.
            Vec base{float(col[0]),float(col[1]),float(col[2])};
            if(lights && sky.valid()){
                Vec c=sky.ambient+sky.direct*(diffuse*visibility);
                float mean=(c.x+c.y+c.z)/3;
                base.x*=1+(c.x-mean)/1024;
                base.y*=1+(c.y-mean)/1024;
                base.z*=1+(c.z-mean)/1024;
            }
            Vec rgb=base*gain+shine+Vec{1,.96f,.9f}*(specular*visibility);
            if(lights)for(unsigned j=0;j<std::min(count,map.economy?4u:16u);++j){
                auto& l=points[j];
                auto d=l.position-p[i];
                float atten=1-d.dot(d)/(l.radius*l.radius);
                if(atten<=0)continue;
                auto L=d.unit();
                float lambert=std::max(0.f,normal.dot(L));
                if(lambert<=0)continue;
                float highlight=glossy?.7f*std::pow(std::max(0.f,normal.dot((L+view).unit())),water?48.f:24.f):0.f;
                float visible=shadows && mapped?map.localVisibility(p[i],l.position):1.f;
                // Diffuse light follows albedo. Specular light keeps the
                // emitter colour even on dark metal.
                Vec diffuseLight{l.color.x*base.x,l.color.y*base.y,l.color.z*base.z};
                rgb=rgb+(diffuseLight*(lambert/128.f)+l.color*highlight)*(atten*atten*visible);
            }
            if(mist){
                auto dist=camera.pose.inverseRigid(p[i]).z;
                float fade=.20f*std::clamp((dist-240)/420,0.f,1.f)*std::clamp((focus.z+28-p[i].z)/55,0.f,1.f);
                rgb=rgb+(Vec{133,143,153}-rgb)*fade;
            }
            if(!rgb.finite())continue;
            auto pack=[](float c){return std::uint8_t(std::clamp(c+.5f,0.f,255.f));};
            col[0]=pack(rgb.x);col[1]=pack(rgb.y);col[2]=pack(rgb.z);
        }
    }
};
}
