// Standalone C++20 regression for projected terrain. No game data required.
#include "ps2/rta_terrain.hpp"
#include <cassert>

int main(){
    using namespace champions;
    auto terrain=std::make_unique<ps2::live::Terrain>();
    auto& t=*terrain;
    std::array<render::Pixel,1> texels{{{80,90,100,255}}};
    t.images={{1,1,texels},{1,1,texels}};
    t.world.materials={{0,1,1},{1,1,1}};
    t.world.vertices.resize(129);
    t.world.vertices[0]={{0,0,10},0,0,{20,30,40,50}};
    t.world.vertices[1]={{1,0,10},1,0,{30,40,50,60}};
    t.world.vertices[2]={{0,1,10},0,1,{40,50,60,70}};
    t.world.vertices[128]={{1,1,10},1,1,{50,60,70,80}};
    // Vertex 128 aliases slot zero twice, including within one triangle.
    // A repeated index must still drop the degenerate triangle.
    t.world.indices={0,1,2, 0,1,128, 2,0,128, 0,0,1, 0,1,2};
    Bounds box{{0,0,-1},{1,1,10}};
    t.world.meshes={{0,3,1,box},{3,9,0,box},{12,3,1,box}};
    t.view={{},1,1};
    t.depthScale=1000;
    t.depthBias=-1;
    t.plan(320,112,1);
    assert(t.groups.size()==2 && t.words==4);
    assert(t.groups[0].material==0 && t.groups[0].count==2);
    assert(t.groups[1].material==1 && t.groups[1].first==2 && t.groups[1].count==2);
    assert((t.triangleIds==std::vector<unsigned>{3,6,0,12}));
    assert(t.triangles[0].p[0].u==0 && t.triangles[0].p[2].u==1);
    assert(t.triangles[1].p[1].color==t.world.vertices[0].color);
    assert(t.triangles[1].p[2].color==t.world.vertices[128].color);
    assert(t.triangles[2].p[0].screen.z==99);

    // Repeated presentation must still reset per-frame state. An isolated
    // view can reuse the immutable projection until any input changes.
    t.drawn=t.cleared=true;
    t.plan(320,112,1);
    assert(!t.drawn && !t.cleared && t.previewPlan);
    t.view.pose.origin.z=5;
    t.plan(320,112,1);
    assert(t.triangles[0].p[0].screen.z==199);
    t.depthBias=-2;
    t.plan(320,112,1);
    assert(t.triangles[0].p[0].screen.z==198);
    t.depthScale=500;
    t.plan(480,144,1);
    assert(t.triangles[0].p[0].screen.z==98 && t.triangles[0].p[1].screen.x==576);
    t.plan(320,112,1);
    assert(t.triangles[0].p[1].screen.x==384);
    t.localLights.count=1;
    t.localLights.sources[0]={{0,0,10},{5,4,3},1};
    t.plan(320,112,1);
    assert(t.triangles[0].p[0].color[0]==25);
    t.localLights.sources[0].position.x=3;
    t.plan(320,112,1);
    assert(t.triangles[0].p[0].color[0]==20);
    // CPU shading invalidates the projection before writing to it.
    t.previewPlan=false;
    t.triangles[0].p[0].color[0]=99;
    t.plan(320,112,1);
    assert(t.triangles[0].p[0].color[0]==20);
    t.images[0]={};
    t.plan(320,112,1);
    assert(t.triangles.empty() && !t.previewPlan && t.groups.empty());
    t.images[0]={1,1,texels};
    t.plan(320,112,1);
    assert(t.triangles.size()==4);
    t.world.vertices[128].position.z=-1;
    t.plan(320,112,2);
    assert((t.triangleIds==std::vector<unsigned>{3,4,6,7,0,12}));
    for(auto& tri:t.triangles)for(auto& p:tri.p)
        assert(p.screen.finite() && p.screen.z>=1 && p.screen.z<=65535);
    t.world.vertices[128].position.z=10;
    t.plan(320,112);
    assert(!t.previewPlan && t.triangles.size()==4);
    t.plan(320,112,2);
    t.reset(0);
    assert(t.triangles.empty() && !t.previewPlan);
}
