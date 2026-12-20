#include "champions/lighting.hpp"
#include <cassert>

int main(){
    using namespace champions;
    using namespace champions::lighting;
    StationaryLights tracker;
    auto observe=[&](unsigned tick,unsigned zone,unsigned epoch){
        Light lights[]={{{1,2,3},{90,60,12},48},{{float(tick),8,2},{90,60,12},48}};
        tracker.select(lights,zone,tick,epoch,{});
        assert(!lights[1].shadow);
        return lights[0].shadow;
    };
    for(unsigned t=1;t<8;t++)assert(!observe(t,1,0));
    assert(observe(8,1,0) && !observe(9,1,1));
    for(unsigned t=10;t<16;t++)assert(!observe(t,1,1));
    assert(observe(16,1,1) && !observe(17,2,1));
    Flame flame;
    for(int i=0;i<60;i++)assert(flame.observe(false,true)==1);
    for(int i=0;i<12;i++)assert(flame.observe(true,true)==1);
    for(int i=0;i<60;i++)assert(flame.observe(false,false)==1);
    for(int i=0;i<48;i++)flame.observe(false,true);
    assert(flame.observe(false,true)==0 && flame.observe(true,true)==1);
    Vec power;
    assert(!radiance({90,90,90},1,60,power));
    assert(radiance({145,145,145},1,60,power) && power.x>0);
    assert(!radiance({145,145,145},0,60,power));
    Frame f;
    Scene scene;
    scene.reset(1);
    scene.camera.fx=scene.camera.fy=1;
    scene.vertices={{{-10,-10,5}},{{10,-10,5}},{{0,10,5}}};
    scene.indices={0,1,2};
    scene.meshes.push_back({0,3,0});
    scene.nodes.push_back({Kind::surface,0,0});
    scene.nodes.push_back({Kind::player,0});
    auto update=[&](Vec dir){f.build(scene,1000,0,dir,true);};
    update({0,0,1});
    assert(f.map.visibility({0,0,0})==0 && f.map.visibility({0,0,5})==1);
    Vec point{};
    float clip[4]={0,0,200,2};
    assert(f.fromClip(clip,100,100,point) && std::abs(point.z-10)<.001f);
    clip[3]=0;
    assert(!f.fromClip(clip,100,100,point));
    assert(f.map.localVisibility({0,0,2},{0,0,3})<1);
    assert(f.map.localVisibility({0,0,6},{0,0,7})==1);
    auto sky=f.map.reflect({40,40,40},{0,0,1});
    assert(sky.z>f.map.reflect({40,40,40},{0,0,-1}).z);
    scene.nodes[1].local.origin.x=30;
    update({0,0,1});
    assert(f.map.visibility({0,0,0})==1 && f.map.visibility({30,0,0})==0);
    update({1,0,1});
    assert(f.map.visibility({30,0,0})>0);
    {
        auto duo=scene;
        duo.nodes.push_back({Kind::player,0});
        duo.nodes.back().local.origin={10,0,240};
        Frame shared;
        for(float x:{-120.f,120.f}){
            duo.nodes[2].local.origin={x,0,240};
            shared.build(duo,1000,0,{0,0,1},false,true,nullptr,{},0,{},true);
            assert(shared.focus.x==0 && shared.focus.z==240);
        }
    }
    render::Triangle tri{};
    for(int i=0;i<3;++i){
        tri.p[i].screen={float(i==1?120:80),float(i==2?120:80),100};
        tri.p[i].color={100,100,100,85};
    }
    auto lit=[&](){
        auto t=tri;
        f.shade(t,100,100,false,true,false,false,false);
        assert(t.p[0].color[3]==85);
        return t.p[0].color[0];
    };
    auto base=lit();
    f.add({{0,0,0},{35,0,0},25});
    assert(lit()>base);
    update({1,0,1});
    assert(f.count==0 && lit()==base);
    f.build(scene,1000,0,{0,0,1},true,true);
    assert(f.map.samples.size()==192u*192u && f.map.visibility({30,0,0})==0);
    auto miss=f.map.reflect({400,400,400},{0,0,1},{10,30,70},{111,120,140});
    assert(miss.x==111 && miss.z==140);
    f.add({{0,0,0},{1,0,0},32});
    for(int i=1;i<=4;i++)f.transient({{float(i*10),0,0},{10,0,0},32},1);
    f.transient({{1,0,0},{100,0,0},32},1);
    assert(f.count==4 && f.points[0].color.x==1);
    f.transient({{40,0,0},{100,0,0},32},1);
    assert(f.count==4 && f.points[3].position.x==40);
    f.transient({{41,0,0},{150,0,0},32},1);
    assert(f.count==4 && f.points[3].position.x==41);
    // Static casts and texture colour survive an empty gameplay draw list.
    Scene level=scene;
    level.nodes[1].local.origin={};
    level.meshes[0].instance=1;
    for(auto& vertex:level.vertices)level.meshes[0].bounds.add(vertex.position);
    std::array<render::Pixel,1> solid={{{166,37,88,0}}};
    render::Image palette{1,1,solid};
    scene.nodes[1].enabled=false;
    f.build(scene,1000,0,{0,0,1},true,false,&level,{&palette,1},1);
    assert(f.map.visibility({0,0,0})==0);
    assert(f.map.samples[192*384+192].color.x==166);
    // Rebuild a multi-band map with overlapping roofs, depth ties and
    // an exhausted budget. Compare every surface against serial casting.
    for(bool low:{false,true}){
        Map serial;
        serial.begin({},{0,0,1},low);
        Scene roofs=level;
        roofs.vertices.clear();
        roofs.indices.clear();
        Frame parallel;
        for(unsigned i=0;i<32;++i){
            float z=float((i*3)%7)*3;
            Vertex a{{-180,-175,z}},b{{181,-178,z+1}},c{{1,180,z+2}};
            serial.cast(a.position,b.position,c.position,{},palette,&a,&b,&c);
            for(auto v:{a,b,c}){
                roofs.indices.push_back(unsigned(roofs.vertices.size()));
                roofs.vertices.push_back(v);
                roofs.meshes[0].bounds.add(v.position);
            }
        }
        roofs.meshes[0].count=unsigned(roofs.indices.size());
        parallel.build(scene,1000,0,{0,0,1},true,low,&roofs,{&palette,1},1);
        auto equal=[](const Map::Sample& a,const Map::Sample& b){
            return a.z==b.z && a.color.x==b.color.x && a.color.y==b.color.y && a.color.z==b.color.z;
        };
        const auto& terrain=parallel.terrain;
        assert(terrain.budget==serial.budget);
        assert(std::equal(serial.samples.begin(),serial.samples.end(),terrain.samples.begin(),terrain.samples.end(),equal));
        assert(std::equal(serial.lower.begin(),serial.lower.end(),terrain.lower.begin(),terrain.lower.end(),equal));
    }
    Vertex uv{};
    auto roof=[&](float height,bool cutout){
        f.map.cast({-10,-10,height},{10,-10,height},{0,10,height},{},palette,&uv,&uv,&uv,cutout);
    };
    roof(15,true);
    assert(f.map.samples[192*384+192].z==5);
    roof(15,false);
    assert(f.map.samples[192*384+192].z==15 && f.map.lower[192*384+192].z==5);
    assert(f.map.localVisibility({0,0,2},{0,0,3})<1);
    assert(f.map.reflect({0,0,0},{0,0,1}).x==166);
    assert(f.map.reflect({0,0,20},{0,0,-1}).x==166);
    for(bool low:{false,true}){
        Map m;
        m.begin({},{0,0,1},low);
        m.cast({-10,-10,6},{10,-10,6},{0,10,6},{19,2,3});
        m.cast({-10,-10,12},{10,-10,12},{0,10,12},{28,2,3});
        assert(m.reflect({0,0,19},{0,0,-1}).x==28);
        assert(m.reflect({0,0,0},{0,0,1}).x==(low?28:19));
        assert(m.reflect({400,400,0},{0,0,1}).z==200);
        assert(m.visibility({400,400,0})==1);
    }
    f.build(scene,1000,0,{0,0,1},true,false,nullptr);
    assert(f.map.visibility({0,0,0})==1);
    scene.camera.pose.x={0,1,0};
    scene.camera.pose.y={-1,0,0};
    update({1,0,1});
    assert(f.sun.x>.7f && f.sun.y==0);
    lighting::Environment lightingData{{130,30,30},{180,60,60},{0,0,1}};
    f.build(scene,1000,0,{1,0,1},false,false,nullptr,{},0,lightingData);
    assert(f.sun.z==1 && f.sky.valid());
    assert(f.map.samples.empty() && f.terrain.samples.empty() && !f.revision);
    auto colored=lit();
    lightingData.direction.x=INFINITY;
    f.build(scene,1000,0,{0,0,1},false,false,nullptr,{},0,lightingData);
    assert(!f.sky.valid() && f.sun.z==1 && lit()<colored);
}
