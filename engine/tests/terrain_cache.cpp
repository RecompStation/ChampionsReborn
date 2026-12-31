// Standalone C++20. Also builds against the original planner for timings.
#include "ps2/rta_terrain.hpp"
#include <cassert>
#include <chrono>
#include <cstdio>

using namespace champions;
using Terrain=ps2::live::Terrain;
static const std::array<render::Pixel,1> texels{{{128,128,128,255}}};

static void add(Terrain& t,Id mat,float x,float y,float z){
    auto& w=t.world;
    Id at=Id(w.vertices.size());
    w.meshes.push_back({Id(w.indices.size()),3,mat,{{x,y,z},{x+4,y+4,z}}});
    w.vertices.push_back({{x,y,z},0,0,{128,128,128,255}});
    w.vertices.push_back({{x+4,y,z},1,0,{128,128,128,255}});
    w.vertices.push_back({{x,y+4,z},0,1,{128,128,128,255}});
    w.indices.insert(w.indices.end(),{at,at+1,at+2});
}

static void grid(Terrain& t,Id size,Id offset){
    t.world.materials.clear();
    constexpr Id count=191;
    for(Id i=0;i<count;i++)t.world.materials.push_back({i,1,1});
    t.maps.resize(count);
    t.images.assign(count,{1,1,texels});
    t.view={{},1,1};
    t.depthScale=4096;t.depthBias=-1;
    for(Id i=0;i<size*size;i++){
        auto coord=[&](Id v){return 6.f*(float(v)-float(size)/2);};
        add(t,(i*79+offset)%count,coord(i%size),coord(i/size),float(112+i%32));
    }
}

// Preserve the two independent spatial queries and the original stable
// material sort as the reference. Check every visible ID and emitted group.
static void check(Terrain& t,Vec center,const Camera* camera,std::uint64_t revision){
    std::vector<Id> ids;
    std::vector<unsigned char> priority(t.maps.size());
    auto screen=[&](const Bounds& box){
        return camera && (camera!=&t.view || t.inRange(box)) && camera->visible(box,{});
    };
    t.spatial.query(t.world.meshes,[&](const Bounds& box){
        auto a=box.lo-center,b=box.hi-center;
        return (a.x<360 && a.y<360 && a.z<360 && b.x>-360 && b.y>-360 && b.z>-360) || screen(box);
    },ids);
    for(auto i:ids){
        auto& m=t.world.meshes[i];
        priority[m.material]=std::max<unsigned char>(priority[m.material],screen(m.bounds)?2:1);
    }
    t.prepare(center,camera,0);
    assert(priority==t.needed);
    t.images.assign(t.maps.size(),{1,1,texels});
    t.spatial.query(t.world.meshes,[&](const Bounds& box){
        return t.inRange(box) && t.view.visible(box,{});
    },ids);
    std::stable_sort(ids.begin(),ids.end(),[&](Id a,Id b){
        return t.world.meshes[a].material<t.world.meshes[b].material;
    });
    t.plan(320,112,revision);
    assert(ids==t.visible);
    assert(t.triangles.size()==ids.size() && t.triangleIds.size()==ids.size());
    std::size_t group=0;
    for(std::size_t i=0;i<ids.size();++i){
        const auto& m=t.world.meshes[ids[i]];
        assert(t.triangleIds[i]==m.first);
        assert(t.triangles[i].material.texture==m.material);
        if(!i || m.material!=t.world.meshes[ids[i-1]].material){
            assert(group<t.groups.size() && t.groups[group].first==i);
            assert(t.groups[group].material==m.material);
            ++group;
        }
        assert(i<t.groups[group-1].first+t.groups[group-1].count);
    }
    assert(t.groups.size()==group && t.words==2*group);
}

static void bench(Terrain& t){
    using Clock=std::chrono::steady_clock;
    for(unsigned moving:{0,1}){
        std::vector<double> prepare,plan;
        std::size_t checksum=0;
        for(unsigned f=0;f<240;++f){
            t.view.pose.origin.x=moving?float(f%91)-45:0;
            auto center=t.view.pose.point({0,0,320});
            auto start=Clock::now();
            t.prepare(center,&t.view,0);
            auto split=Clock::now();
            t.plan(320,112,1);
            auto end=Clock::now();
            if(f>=40){
                prepare.push_back(std::chrono::duration<double,std::micro>(split-start).count());
                plan.push_back(std::chrono::duration<double,std::micro>(end-split).count());
                checksum+=t.triangles.size()+t.groups.size()+t.needed[0];
            }
        }
        std::sort(prepare.begin(),prepare.end());std::sort(plan.begin(),plan.end());
        std::printf("%s priority median/p95 %.2f/%.2f us, plan median/p95 %.2f/%.2f us, checksum %zu\n",
                    moving?"moving":"still",prepare[100],prepare[189],plan[100],plan[189],checksum);
    }
}

int main(int argc,char**){
    auto storage=std::make_unique<Terrain>();
    auto& t=*storage;
    if(argc>1){grid(t,96,0);bench(t);return 0;}
    // Replace a level without changing the camera, revision or vector sizes.
    for(Id offset:{0u,13u}){
        t.reset(1);
        grid(t,7,offset);
        check(t,{0,0,320},&t.view,1);
    }
    for(Id offset:{0u,13u}){
        t.reset(1);
        grid(t,33,offset);
        Vec center{0,0,320};
        check(t,center,&t.view,1);
        check(t,center,&t.view,1);
        // Texture eviction cannot invalidate static order or permit a partial draw.
        auto m=t.groups.back().material;
        t.images[m]={};
        t.plan(320,112,1);
        assert(t.groups.empty() && t.triangles.empty() && t.visible.empty());
        check(t,center,&t.view,1);
        for(int x=-220;x<=220;x+=17){
            t.view.pose.origin.x=float(x);
            check(t,center,&t.view,1);
        }
        t.view.pose.origin.x=0;
        check(t,{900,0,320},&t.view,1);
        check(t,center,&t.view,1);
        t.depthScale=250;
        check(t,center,&t.view,1);
        t.depthBias=-4;
        check(t,{900,0,320},&t.view,1);
        auto preview=t.view;
        check(t,{900,0,320},&preview,0);
        check(t,{900,0,320},nullptr,0);
        check(t,{900,0,320},&t.view,1);
        add(t,1,0,0,20);
        check(t,{900,0,320},&t.view,2);
        assert(t.needed[1]==2);
    }
    t.reset(1);
    grid(t,3,0);
    add(t,none,0,0,20);
    t.plan(320,112,1);
    assert(t.groups.empty() && t.triangles.empty() && t.visible.empty());
    std::puts("Terrain cache passed");
}
