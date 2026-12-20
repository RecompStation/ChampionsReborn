// Standalone C++20, no runtime, ISO or GPU.
#include "champions/glb.hpp"
#include <cassert>
using namespace champions;

int main(){
    Exchange frames;
    auto* a=frames.begin(1);
    a->camera={{},1,1};
    Vec p{2,-1,4};
    auto r=a->camera.unproject(a->camera.project(p))-p;
    assert(r.dot(r)<1.e-8f);
    a->vertices={{{-1,-1,0},0,0,{}},{{1,-1,0},1,0,{}},{{0,1,0},0,1,{}}};
    a->indices={0,1,2};
    a->materials.push_back({0,16,16,false});
    a->meshes.push_back({0,3,0,{}});
    for(auto& v:a->vertices)a->meshes[0].bounds.add(v.position);
    a->nodes.push_back({Kind::player,0,none,0});
    a->nodes[1].local.origin={0,0,4};
    a->nodes.push_back({Kind::surface,1,0});
    a->nodes.push_back({Kind::surface,0,0});
    a->nodes.back().local.origin={100,0,4};
    frames.publish(a);
    auto original=frames.acquire();
    unsigned count=0;
    original->visit(original->camera,[&](Id id,Transform pose,const Mesh&){
        ++count;assert(id==2 && pose.origin.z==4);
    });
    assert(count==1);
    auto hit=original->pick({},{0,0,1});
    assert(hit.node==2 && hit.distance==4);
    Scene edited=*original;
    edited.nodes[1].enabled=false;
    assert(edited.pick({},{0,0,1}).node==none);
    edited.nodes[3].local.origin.x=0;
    assert(edited.pick({},{0,0,1}).node==3);
    edited.nodes[3].parent=3;
    Transform t;
    assert(!edited.resolve(3,t));
    frames.publish(frames.begin(2));
    auto second=frames.acquire();
    frames.publish(frames.begin(3));
    assert(!frames.begin(4));
    assert(original->frame==1 && original->nodes[1].enabled);
    second.reset();
    assert(frames.begin(5)->nodes.size()==1);
    frames.publish(nullptr);
    assert(!frames.acquire());
}
