#pragma once
#include "campaign_combat.hpp"

// A preview borrows no gameplay or save state. Instances of the same clip
// share geometry, textures and pose. Their roots stay in world coordinates.
namespace champions::assets {
struct CampaignPreview : Asset {
    struct Group {
        Asset model;
        std::vector<Transform> instances;
        Id light{},first{};
    };
    Walk walk;
    Patrol patrol;
    bool defending=false;
    std::vector<std::string> speakers;
    std::vector<Group> groups;
    Asset dome;
    std::array<Lighting,3> lights{};
    Pixel background{};
    Vec spawn{};
    bool closeUp=false;
    Id frames()const{
        Id n=rig.frames;
        for(auto& g:groups)n=std::max(n,Id(g.model.rig.frames));
        return n;
    }
    static void cutouts(Asset& asset){
        for(auto& m:asset.scene.materials)if(m.texture!=none){
            bool clear=false,solid=false;
            for(auto p:asset.textures[m.texture].rgba){
                clear|=p[3]<32;solid|=p[3]>=128;
            }
            m.cutout=m.textureAlpha=clear && solid;
        }
    }
    void load(std::istream& in){
        if(in.peek()!='K')return Asset::load(in);
        Reader r{in};
        require(r.number()==0x324e534b); // KSN2
        walk.area=r.number();walk.seed=r.number();
        require(walk.area<3);
        spawn=r.vec();
        auto sky=r.vec();
        background=Lighting{sky}.shade({});
        for(int i=0;i<2;i++)
            lights[i]={r.vec(),r.vec(),r.vec().unit(),r.vec(),r.vec().unit()};
        lights[2].ambient={128,128,128};
        Asset::load(in,true);
        // Terrain alpha carries material data. Treating it like a sprite
        // mask punches holes through the ground and cuts out bridge beams.
        Asset::sample(0,&lights[0]);
        if(!walk.area){
            dome.load(in,true);
            dome.sample(0,&lights[2]);
        }
        Id count=r.number(),instances=0;
        require(count && count<=128);
        groups.resize(count);
        for(auto& group:groups){
            group.light=r.number();
            auto role=r.number();
            require(role<=Walk::Hero);
            group.first=instances;
            Id n=r.number();
            require(group.light<lights.size() && n && n<=2048-instances);
            instances+=n;
            for(Id i=0;i<n;i++){
                Vec pos=r.vec();
                walk.add(role,pos);
                float angle=r.scalar(),s=std::sin(angle),c=std::cos(angle);
                group.instances.push_back({{c,s,0},{-s,c,0},{0,0,1},pos});
            }
            group.model.load(in,true);
            // Actor alpha also carries surface effects such as gloss.
            if(group.light!=1)cutouts(group.model);
        }
        require(walk.objects.back().role==Walk::Hero && groups.back().instances.size()==1);
        walk.read(r,spawn);
        if(walk.area==1)patrol.load(r,walk,scene,walk.start);
        if(!walk.area){
            patrol.load(r,walk,scene,r.vec());
            speakers.resize(walk.objects.size());
            for(Id i=0;i<walk.objects.size();++i)if(walk.objects[i].role==Walk::Npc){
                auto name=r.blob();
                speakers[i].assign(name.begin(),name.end());
            }
        }
        require(in.peek()==std::char_traits<char>::eof());
        closeUp=true;
        sample(0);
    }
    float time{};
    void sample(float frame){
        if(groups.empty())return Asset::sample(frame);
        time=frame;
    }
    Camera view(float yaw,float pitch,float zoom=1)const{
        auto camera=Asset::view(yaw,pitch,closeUp?1:zoom);
        if(closeUp)camera.pose.origin=walk.player+Vec{0,0,35}-camera.pose.z*(470.f/zoom);
        return camera;
    }
    void draw(render::Target& target,const Camera& camera){
        if(groups.empty())return Asset::draw(target,camera);
        if(!walk.area){
            dome.scene.nodes.front().local.origin=camera.pose.origin;
            dome.draw(target,camera,false,background);
            target.clearDepth();
        }
        Asset::draw(target,camera,!walk.area,background);
        for(auto& g:groups){
            auto n=g.model.rig.frames;
            Id index=g.first;
            for(auto& transform:g.instances){
                auto& object=walk.objects[index++];
                if(object.role==Walk::Basket && object.used)continue;
                auto frame=n?std::fmod(time,float(n)):0;
                if(object.role==Walk::Chest || object.role==Walk::Door){
                    if(n)frame=std::min(float(n-1),object.elapsed*30);
                    if(object.role==Walk::Door && object.elapsed>1.5f)continue;
                }
                if(object.role==Walk::Hero){
                    if(walk.moving && n)frame=std::fmod(walk.stride,float(n));
                    float c=std::cos(walk.heading),s=std::sin(walk.heading);
                    transform={{c,s,0},{-s,c,0},{0,0,1},walk.player};
                }
                g.model.scene.nodes.front().local=transform;
                // Full-bright lamps can share a single pose. Lit instances
                // need normals rotated into each object's own orientation.
                if(object.role==Walk::Hero && patrol.swing){
                    auto& clip=patrol.attacks[patrol.casting];
                    std::swap(g.model.rig,clip);
                    g.model.sample(float(g.model.rig.frames-1)*patrol.swing/(patrol.casting?32:22),&lights[g.light]);
                    std::swap(g.model.rig,clip);
                }else if(g.light!=2 || &transform==&g.instances.front())
                    g.model.sample(frame,&lights[g.light]);
                g.model.draw(target,camera,true);
            }
        }
        if(walk.area==1 || defending)patrol.draw(target,camera,walk,lights[1]);
    }
};
}
