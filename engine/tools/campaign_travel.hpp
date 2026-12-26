#pragma once
#include "campaign_preview.hpp"

namespace champions::assets {
// All three scenes are prepared before the first move. State is private to
// this exploration run. No game slot, save card or live lobby is involved.
struct Journey {
    std::array<CampaignPreview,3> areas;
    Id current{};
    CampaignPreview& active(){return areas[current];}
    void load(){
        for(Id i=0;i<areas.size();i++){
            std::ifstream data("area"+std::to_string(i)+".bin",std::ios::binary);
            auto& a=areas[i];
            a.load(data);
            require(!a.groups.empty() && a.walk.area==i && a.walk.seed==areas[0].walk.seed);
            auto p=a.walk.start;
            require(a.walk.floor(a.scene,p,24));
        }
    }
    void restore(std::istream& in){
        require(bool(in>>current) && current<areas.size());
        in>>std::ws;
        if(in.peek()=='a'){
            std::string mode;
            require(bool(in>>mode) && mode=="arrival");
        }else for(auto& a:areas)a.walk.restore(in,a.scene);
        areas[1].patrol.restore(in,areas[1].walk,areas[1].scene);
    }
    void save(std::ostream& out)const{
        out<<current<<'\n';
        for(auto& a:areas)a.walk.save(out);
        areas[1].patrol.save(out);
        require(bool(out.flush()));
    }
    void use(){
        auto& a=active();
        if(current==1 && a.patrol.pickup(a.walk))return;
        int next=a.walk.interact();
        if(next<0)return;
        require(next<3 && Id(next)!=current);
        auto& dest=areas[next];
        dest.walk.arrive(current);
        Vec test=dest.walk.player;
        require(dest.walk.floor(dest.scene,test,24));
        a.walk.animate(false,a.groups.back().model);
        if(current==1 && !a.patrol.dropped)a.patrol.reset();
        current=Id(next);
        dest.closeUp=true;
    }
    std::string title(){
        static constexpr const char* names[]={"Kelethin","Lesser Faydark | Lift","Greater Faydark | Gate"};
        auto& walk=active().walk;
        auto o=walk.nearest();
        const char* action="WASD Move   M Map   F Recall   Tab Overview";
        if(o)switch(o->role){
            case Walk::Npc:action="E   Talk";break;
            case Walk::Gate:action=current?"E   Return to Kelethin":"E   Preview gate to Greater Faydark";break;
            case Walk::Lift:action=current?"E   Ride up to Kelethin":"E   Ride down to Lesser Faydark";break;
            case Walk::Basket:action="E   Break basket";break;
            case Walk::Chest:action="E   Open chest";break;
            case Walk::Door:action="E   Open gate";break;
            case Walk::Waypoint:action=o->used?"E   Set checkpoint again":"E   Activate checkpoint";break;
            default:break;
        }
        if(!o && current && std::max(std::abs(walk.player.x-walk.start.x),
                                     std::abs(walk.player.y-walk.start.y))>900)
            action="Preview boundary   |   F   Return to checkpoint";
        auto label=std::string(names[current])+"   |   ";
        if(!current){
            if(active().defending)label+="J Attack  K Flame Nova   |   ";
            else label+="I Inventory  Q Quests  C Opening   |   ";
        }
        if(current==1){
            label+=active().patrol.hint(walk);
            if(!o || (active().patrol.dropped && active().patrol.nearby(walk)))return label;
            label+="   |   ";
        }
        return label+action;
    }
};

// Rasterise the local floor once per scene. The walk solver still tests the
// original triangles, so the map's coarser resolution never affects movement.
struct TrailMap {
    static constexpr int side=1024;
    std::vector<unsigned char> grid;
    Vec center;
    void build(const CampaignPreview& a){
        center=a.walk.area?a.walk.start:Vec{};
        grid.assign(side*side,0);
        auto& s=a.scene;
        for(std::size_t i=0;i<s.indices.size();i+=3){
            auto point=[&](int n){return (s.vertices[s.indices[i+n]].position-center)*.125f;};
            auto p=point(0),q=point(1),r=point(2);
            auto u=q-p,v=r-p,n=u.cross(v);
            if(std::abs(n.z)<.01f || n.z*n.z<.6f*n.dot(n))continue;
            if(!a.walk.area && (p.z<0 || p.z>25))continue;
            auto cell=[](float x){return std::clamp(int(std::floor(x))+side/2,0,side-1);};
            int left=cell(std::min({p.x,q.x,r.x})),right=cell(std::max({p.x,q.x,r.x}));
            int bottom=cell(std::min({p.y,q.y,r.y})),top=cell(std::max({p.y,q.y,r.y}));
            for(int y=bottom;y<=top;y++)for(int x=left;x<=right;x++){
                Vec d{float(x-side/2)+.5f-p.x,float(y-side/2)+.5f-p.y,0};
                float b=d.cross(v).z/n.z,c=u.cross(d).z/n.z;
                if(b>=0 && c>=0 && b+c<=1)grid[side*y+x]=1;
            }
        }
    }
    void draw(std::vector<Pixel>& pixels,const Walk& walk,float yaw,int width=768)const{
        int mid=width-103;
        constexpr int top=103,r=83;
        float c=std::cos(yaw),s=std::sin(yaw);
        auto put=[&](int x,int y,Pixel ink){
            if(x*x+y*y<=r*r)pixels[width*(top+y)+mid+x]=ink;
        };
        Vec p=(walk.player-center)*.125f;
        for(int j=-r;j<=r;j++)for(int i=-r;i<=r;i++){
            int x=int(side/2+p.x+c*i-s*j),y=int(side/2+p.y-s*i-c*j);
            bool solid=x>=0 && y>=0 && x<side && y<side && grid[y*side+x];
            put(i,j,i*i+j*j>(r-2)*(r-2)?Pixel{188,157,93,255}:
                solid?Pixel{93,95,76,255}:Pixel{23,30,34,255});
        }
        for(auto& obj:walk.objects){
            Pixel color;
            switch(obj.role){
            case Walk::Npc:color={145,242,154,255};break;
            case Walk::Gate:case Walk::Lift:color={91,211,255,255};break;
            case Walk::Waypoint:color=obj.used?Pixel{112,248,141,255}:Pixel{221,195,255,255};break;
            case Walk::Door:case Walk::Basket:case Walk::Chest:
                if(obj.used)continue;
                color={254,188,76,255};break;
            default:continue;
            }
            auto d=(obj.pos-walk.player)*.125f;
            float scale=std::max(1.f,std::hypot(d.x,d.y)/(r-5));
            if(scale>1 && obj.role!=Walk::Lift && obj.role!=Walk::Gate && obj.role!=Walk::Waypoint)continue;
            int x=int((c*d.x-s*d.y)/scale),y=int((-s*d.x-c*d.y)/scale);
            for(int j=-3;j<=3;j++)for(int i=-3;i<=3;i++)if(std::abs(i)+std::abs(j)<=3)put(x+i,y+j,color);
        }
        for(int y=-4;y<=4;y++)for(int x=-4;x<=4;x++)if(x*x+y*y<=15)put(x,y,{255,255,241,255});
    }
};
}
