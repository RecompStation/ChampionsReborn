#pragma once
#include "champions/assets.hpp"
#include <iomanip>

namespace champions::assets {
struct Walk {
    enum Role : Id {Decor,Gate,Door,Chest,Npc,Waypoint,Basket,Tree,Hero,
                    LiftReturn,GateReturn,Lift,Blocker,Trigger};
    struct Object {
        Role role;
        Vec pos;
        float radius;
        bool used=false;
        float elapsed=0;
    };
    Id area{},seed{};
    Vec start{},player{},checkpoint{};
    bool moving=false;
    float heading{},stride{};
    animation::Rig alternate;
    std::vector<Object> objects;
    SpatialIndex tree;
    std::vector<Id> nearby;
    static float distance(Vec a,Vec b){
        return std::hypot(a.x-b.x,a.y-b.y);
    }
    void add(Id role,Vec p,float radius=0){
        require(role<=Trigger && radius>=0 && radius<=500);
        objects.push_back({Role(role),p,radius});
    }
    void read(Reader& r,Vec spawn){
        require(alternate.load(r.blob()));
        Id markers=r.number();
        require(markers<=512);
        while(markers--){
            Id type=r.number();
            require(type>=1 && type<=5);
            auto pos=r.vec();
            add(LiftReturn+type-1,pos,r.scalar());
        }
        player=checkpoint=start=spawn;
    }
    bool obstacle(Vec p)const{
        for(auto& o:objects){
            if(std::abs(o.pos.z-p.z)>65)continue;
            float radius=0;
            switch(o.role){
            case Blocker:if(!o.used)radius=o.radius+9;break;
            case Door:if(!o.used && std::abs(p.x-o.pos.x)<157 && std::abs(p.y-o.pos.y)<30)return true;break;
            case Basket:if(!o.used)radius=23;break;
            case Chest:case Npc:radius=22;break;
            case Tree:radius=37;break;
            default:break;
            }
            if(radius && distance(o.pos,p)<radius)return true;
        }
        return false;
    }
    bool floor(const Scene& scene,Vec& p,float step=12){
        if(area && (std::abs(p.x-start.x)>950 || std::abs(p.y-start.y)>950))return false;
        auto hit=scene.support(tree,nearby,p,p.z,step);
        if(hit){p.z=hit.height;return true;}
        for(Vec d:{Vec{5,0,0},Vec{0,5,0}}){
            auto a=scene.support(tree,nearby,p+d,p.z,step);
            if(!a)continue;
            auto b=scene.support(tree,nearby,p-d,p.z,step);
            if(b && std::abs(a.height-b.height)<12){
                p.z=(a.height+b.height)/2;
                return true;
            }
        }
        return false;
    }
    bool wall(const Scene& scene,Vec p){
        // Probe just above step height. A walkable floor can continue
        // underneath a fence, wall or tree trunk.
        tree.query(scene.meshes,[&](const Bounds& b){
            return p.x>=b.lo.x-7 && p.x<=b.hi.x+7 && p.y>=b.lo.y-7 &&
                   p.y<=b.hi.y+7 && b.lo.z<p.z+40 && b.hi.z>p.z+17;
        },nearby);
        for(auto id:nearby){
            auto& m=scene.meshes[id];
            for(Id i=m.first;i<m.first+m.count;i+=3){
                auto at=[&](int j){return scene.vertices[scene.indices[i+j]].position-p;};
                Vec tri[]={at(0),at(1),at(2)};
                auto n=(tri[1]-tri[0]).cross(tri[2]-tri[0]);
                if(n.z*n.z>.25f*n.dot(n))continue;
                Vec points[2];int count=0;
                for(int j=0;j<3;j++){
                    Vec a=tri[j],b=tri[(j+1)%3];
                    if((a.z<28)==(b.z<28))continue;
                    points[count++]=a+(b-a)*((28-a.z)/(b.z-a.z));
                }
                if(count==2){
                    Vec a=points[0],d=points[1]-a;
                    auto q=a-d*std::clamp(a.dot(d)/std::max(.001f,d.dot(d)),0.f,1.f);
                    if(q.x*q.x+q.y*q.y<49)return true;
                }
            }
        }
        return false;
    }
    bool advance(const Scene& scene,Vec& p,Vec delta){
        auto q=p+delta;
        if(obstacle(q))return false;
        // Plank seams can miss the centre ray. Check the footprint and
        // require support ahead of the character.
        bool centre=floor(scene,q);
        float total=0;
        int hits=0;
        float front=0;
        for(Vec d:{Vec{9,0,0},Vec{-9,0,0},Vec{0,9,0},Vec{0,-9,0},
                   Vec{6,6,0},Vec{6,-6,0},Vec{-6,6,0},Vec{-6,-6,0}}){
            auto edge=q+d;
            if(floor(scene,edge,14)){
                total+=edge.z;++hits;
                front=std::max(front,d.dot(delta));
            }
        }
        if(hits+centre<4 || front<=0)return false;
        if(!centre)q.z=total/hits;
        if(wall(scene,q))return false;
        p=q;
        return true;
    }
    void animate(bool run,Asset& hero){
        if(run!=moving){
            std::swap(alternate,hero.rig);
            moving=run;
            stride=0;
        }
    }
    void step(const Scene& scene,Vec& player,float& heading,Vec direction,float dt){
        float length=std::min(dt,.1f)*180;
        if(direction.dot(direction)>0){
            direction=direction.unit();
            heading=std::atan2(direction.x,-direction.y);
            // Substeps bound tunnelling even when rendering a slow frame.
            while(length>0){
                Vec delta=direction*std::min(3.f,length);
                if(!advance(scene,player,delta)){
                    if(delta.x)advance(scene,player,{delta.x,0,0});
                    if(delta.y)advance(scene,player,{0,delta.y,0});
                }
                length-=3;
            }
        }
    }
    void move(const Scene& scene,Asset& hero,Vec direction,float dt){
        auto before=player;
        step(scene,player,heading,direction,dt);
        float travelled=distance(player,before);
        animate(travelled>.001f,hero);
        stride+=travelled*.17f;
        for(auto& obj:objects){
            if(obj.used)obj.elapsed+=dt;
            if(obj.role==Trigger && distance(player,obj.pos)<obj.radius)obj.used=true;
        }
    }
    Object* nearest(){
        Object* result=nullptr;
        float best=1000;
        for(auto& obj:objects){
            if(obj.role!=Gate && obj.role!=Lift && obj.role!=Waypoint && obj.role!=Npc &&
               (obj.used || (obj.role!=Door && obj.role!=Chest && obj.role!=Basket)))continue;
            float d=distance(obj.pos,player);
            float range=obj.role==Lift?115:obj.role==Door?155:obj.role==Gate?100:83;
            if(d<range && d<best && std::abs(player.z-obj.pos.z)<70){best=d;result=&obj;}
        }
        return result;
    }
    int interact(){
        auto obj=nearest();
        if(!obj || obj->role==Npc)return -1;
        obj->used=true;
        if(obj->role==Door)for(auto& o:objects)
            if(o.role==Blocker && distance(o.pos,obj->pos)<100)o.used=true;
        if(obj->role==Waypoint)checkpoint=player;
        if(obj->role==Lift)return area?0:1;
        if(obj->role==Gate)return area?0:2;
        return -1;
    }
    void arrive(Id from){
        player=start;
        if(!area)for(auto& obj:objects)
            if(obj.role==(from==1?LiftReturn:GateReturn))player=obj.pos;
    }
    void save(std::ostream& out)const{
        out<<std::setprecision(9)<<area<<' '<<seed<<' '<<objects.size()<<' ';
        for(auto p:{player,checkpoint})out<<p.x<<' '<<p.y<<' '<<p.z<<' ';
        for(auto& o:objects)out<<o.used;
        out<<'\n';
    }
    void restore(std::istream& in,const Scene& scene){
        Id id,key,n;
        require(bool(in>>id>>key>>n) && id==area && key==seed && n==objects.size());
        for(auto p:{&player,&checkpoint}){
            require(bool(in>>p->x>>p->y>>p->z) && p->finite());
            Vec test=*p;
            if(!floor(scene,test,24))require(advance(scene,test,{.001f,0,0}) ||
                                                advance(scene,test,{-.001f,0,0}));
        }
        for(auto& o:objects){
            char flag;
            require(bool(in>>flag) && (flag=='0'||flag=='1'));
            o.used=flag=='1';
            o.elapsed=o.used?100:0;
        }
    }
};
}
