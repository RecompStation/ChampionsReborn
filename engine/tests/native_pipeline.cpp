// Standalone C++20. Optional argument contains length-prefixed ANM streams.
#include "champions/animation.hpp"
#include "champions/render.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
using namespace champions;
using namespace champions::animation;

int main(int argc,char** argv){
    Scene s;
    s.reset(0);
    s.camera={{},1,1};
    s.vertices={{{-1,-1,1},0,0,{128,128,128,255}},{{1,-1,1},1,0,{128,128,128,255}},
                {{0,1,1},0,1,{128,128,128,255}}};
    s.indices={0,1,2};
    s.materials={{0,1,1,true,0,true},{1,1,1,false,1,false}};
    s.meshes={{0,3,0,{}},{0,3,1,{}}};
    for(auto& m:s.meshes)for(auto& v:s.vertices)m.bounds.add(v.position);
    s.nodes.push_back({Kind::surface,0,0});
    s.nodes.push_back({Kind::surface,0,1});
    s.nodes.back().local.origin.z=1;
    render::Target target(16,16);
    render::Pixel front{0,255,0,128},back{255,0,0,255};
    render::Image maps[]={{1,1,{&front,1}},{1,1,{&back,1}}};
    target.draw(s,s.camera,maps);
    assert(target.pixels[136]==render::Pixel({0,255,0,255}));
    front[3]=0;
    target.draw(s,s.camera,maps);
    assert(target.pixels[136]==back);
    s.nodes.back().enabled=false;
    s.vertices[0].position.z=-1;
    s.meshes[0].bounds.add(s.vertices[0].position);
    front[3]=128;
    target.draw(s,s.camera,maps);
    assert(target.pixels[136][1]==255);
    Rig rig;
    std::array<Transform,64> palette;
    assert(!rig.load({}) && !rig.evaluate(0,palette));
    rig.frames=4;
    rig.bones.resize(2);
    rig.bones[1].parent=0;
    rig.bones[1].translation.value={0,1,0,0};
    rig.bones[0].rotation.value={1,0,0,1};
    rig.keys.push_back({0,0,true,{2,0,0,0}});
    assert(rig.evaluate(1.5f,palette));
    Skin skin;
    Vec v;
    assert(skin.add(0,85) && !skin.deform({},palette,v));
    assert(skin.add(1,170) && !skin.add(2,1) && skin.deform({},palette,v));
    assert(std::abs(v.x-7.f/3)<1.e-5f);
    if(argc==2){
        std::ifstream in(argv[1],std::ios::binary);
        unsigned n,count=0;
        while(in.read(reinterpret_cast<char*>(&n),4)){
            assert(n && n<=16777216);
            std::vector<std::uint8_t> buf(n);
            in.read(reinterpret_cast<char*>(buf.data()),n);
            if(!in || !rig.load(buf)){std::cerr<<"Invalid clip "<<count<<"\n";return 1;}
            for(float time:{0.f,rig.frames*.5f,float(rig.frames-1)}){
                assert(rig.evaluate(time,palette));
                for(unsigned j=0;j<rig.bones.size();j++)assert(palette[j].point({1,2,3}).finite());
            }
            buf.resize(20);
            assert(!rig.load(buf));
            ++count;
        }
        assert(count && in.eof());
        std::cout<<count<<" clips passed\n";
    }
}
