#pragma once
// Renderer-neutral scene. No guest memory, platform or graphics API dependencies.
#include "engine/material.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>
#include <unordered_map>

namespace champions {
struct PlayerStatus {
    float health{},mana{};
    unsigned level{},active{};
};
static_assert(sizeof(PlayerStatus)==16);
using Id=std::uint32_t;
struct Vec {
    float x{},y{},z{};
    Vec operator+(Vec b)const{return {x+b.x,y+b.y,z+b.z};}
    Vec operator-(Vec b)const{return {x-b.x,y-b.y,z-b.z};}
    Vec operator*(float f)const{return {x*f,y*f,z*f};}
    float dot(Vec b)const{return x*b.x+y*b.y+z*b.z;}
    Vec cross(Vec b)const{return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x};}
    bool finite()const{return std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z);}
    Vec unit()const{float n=dot(*this);return n>0?(*this)*(1/std::sqrt(n)):Vec{};}
};
struct Transform {
    Vec x{1,0,0},y{0,1,0},z{0,0,1},origin{};
    Vec rotate(Vec v)const{return x*v.x+y*v.y+z*v.z;}
    Vec point(Vec v)const{return origin+rotate(v);}
    Vec inverseRigid(Vec p)const{
        auto d=p-origin;
        return {x.dot(d),y.dot(d),z.dot(d)};
    }
    Transform compose(const Transform& child)const{
        return {rotate(child.x),rotate(child.y),rotate(child.z),point(child.origin)};
    }
    bool rigid()const{
        auto d=x.cross(y)-z;
        return origin.finite() && std::abs(x.dot(x)-1)<.002f && std::abs(y.dot(y)-1)<.002f &&
               std::abs(x.dot(y))<.002f && d.dot(d)<.00001f;
    }
};
struct Bounds {
    Vec lo{INFINITY,INFINITY,INFINITY},hi{-INFINITY,-INFINITY,-INFINITY};
    void add(Vec v){
        lo={std::min(lo.x,v.x),std::min(lo.y,v.y),std::min(lo.z,v.z)};
        hi={std::max(hi.x,v.x),std::max(hi.y,v.y),std::max(hi.z,v.z)};
    }
    Vec corner(unsigned i)const{return {i&1?hi.x:lo.x,i&2?hi.y:lo.y,i&4?hi.z:lo.z};}
};
// X right, Y down, Z forward. Focal lengths in half-viewport units.
struct Camera {
    Transform pose;
    float fx{},fy{};
    bool valid()const{return pose.rigid() && fx>.01f && fy>.01f && fx<100 && fy<100;}
    Vec project(Vec p)const{
        auto v=pose.inverseRigid(p);
        return {v.x*fx/v.z,v.y*fy/v.z,v.z};
    }
    Vec unproject(Vec n)const{return pose.point({n.x*n.z/fx,n.y*n.z/fy,n.z});}
    bool visible(const Bounds& box,const Transform& model)const{
        unsigned outside=31;
        for(unsigned i=0;i<8 && outside;i++){
            Vec v=pose.inverseRigid(model.point(box.corner(i)));
            outside&=(v.z<=0?1:0)|(v.x*fx < -v.z?2:0)|(v.x*fx>v.z?4:0)|
                     (v.y*fy < -v.z?8:0)|(v.y*fy>v.z?16:0);
        }
        return !outside;
    }
};
struct Vertex { Vec position;float u,v;std::array<std::uint8_t,4> color; };
using engine::render::Material;
struct Mesh {Id first,count,material;Bounds bounds;Id source{},instance{},tint{},equipment{};};
// Immutable within one level. Return original mesh order so equal-depth
// surfaces still have deterministic ordering after the material sort.
struct SpatialIndex {
    struct Branch {Bounds box;Id first,count,right;};
    std::vector<Branch> branches;
    std::vector<Id> order;
    Id build(const std::vector<Mesh>& meshes,Id first,Id count){
        Id node=Id(branches.size());
        Bounds box;
        for(Id i=first;i<first+count;++i){
            auto& b=meshes[order[i]].bounds;
            box.add(b.lo);box.add(b.hi);
        }
        branches.push_back({box,first,count,0});
        if(count>8){
            Vec size=box.hi-box.lo;
            auto axis=[size](Vec p){
                return size.x>=size.y && size.x>=size.z?p.x:size.y>=size.z?p.y:p.z;
            };
            auto center=[&](Id i){
                auto& b=meshes[i].bounds;
                return axis(b.lo)+axis(b.hi);
            };
            auto start=order.begin()+first;
            std::nth_element(start,start+count/2,start+count,[&](Id i,Id j){return center(i)<center(j);});
            build(meshes,first,count/2);
            Id right=build(meshes,first+count/2,count-count/2);
            branches[node].right=right;
        }
        return node;
    }
    // Callers which reduce by material or supply their own ordering can
    // consume leaves directly. Traversal order is not the authored order.
    template<class Predicate,class Emit> void visit(const std::vector<Mesh>& meshes,Predicate&& accept,Emit emit){
        if(order.size()!=meshes.size()){
            branches.clear();order.resize(meshes.size());
            for(Id i=0;i<order.size();++i)order[i]=i;
            if(!order.empty())build(meshes,0,Id(order.size()));
        }
        if(branches.empty())return;
        auto walk=[&](auto& self,Id index)->void{
            auto& b=branches[index];
            if(!accept(b.box))return;
            if(b.right){self(self,index+1);self(self,b.right);return;}
            for(Id i=b.first;i<b.first+b.count;++i)
                if(accept(meshes[order[i]].bounds))emit(order[i]);
        };
        walk(walk,0);
    }
    template<class Predicate> void query(const std::vector<Mesh>& meshes,Predicate accept,std::vector<Id>& ids){
        ids.clear();
        visit(meshes,accept,[&](Id i){ids.push_back(i);});
        std::sort(ids.begin(),ids.end());
    }
};
// Keys are adapter-local. Render work only carries monotonic identities.
struct EntitySet {
    using Key=std::uint64_t;
    struct Item {Key model,identity,last;};
    std::unordered_map<Key,Item> items;
    Key serial{},area{},tick{},epoch{};
    void begin(Key zone,Key frame,Key generation=0){
        if(zone!=area || frame!=tick+1 || epoch!=generation)items.clear();
        tick=frame;area=zone;epoch=generation;
    }
    // A pool can recycle an occupied slot between two render observations,
    // even for an identical model. The next observation must mint a new ID.
    Key invalidate(Key source){
        auto it=items.find(source);
        if(it==items.end())return 0;
        auto old=it->second.identity;
        items.erase(it);
        return old;
    }
    Key observe(Key source,Key model){
        auto& item=items[source];
        if(!item.identity || item.model!=model)item={model,++serial,tick};
        item.last=tick;
        return item.identity;
    }
    void retain(Key source,Key model){
        auto it=items.find(source);
        if(it!=items.end() && it->second.model==model)it->second.last=tick;
    }
    void finish(){
        std::erase_if(items,[&](auto& it){return it.second.last!=tick;});
    }
};
enum class Kind:Id {root,surface,player,enemy,pickup};
constexpr Id none=~Id{};
struct Node {
    Kind kind;
    Id parent=none,mesh=none,slot=none,model=none;
    Transform local{};
    bool enabled=true;
    std::uint64_t identity{};
};
struct Scene {
    std::uint64_t frame{};
    Camera camera;
    std::vector<Node> nodes;
    std::vector<Vertex> vertices;
    std::vector<Id> indices;
    std::vector<Mesh> meshes;
    std::vector<Material> materials;
    struct Support {
        Id mesh=none,triangle=none;
        float height{};
        Vec normal{};
        explicit operator bool()const{return mesh!=none;}
    };
    Support support(SpatialIndex& spatial,std::vector<Id>& nearby,Vec toe,float base,float range)const{
        Support best;
        if(!toe.finite() || !std::isfinite(base) || !std::isfinite(range) || range<=0)return best;
        spatial.query(meshes,[&](auto& b){
            return b.lo.x<=toe.x && toe.x<=b.hi.x && b.lo.y<=toe.y && toe.y<=b.hi.y &&
                b.lo.z<base+range && b.hi.z>base-range;
        },nearby);
        for(auto id:nearby){
            const auto& m=meshes[id];
            for(Id j=m.first;j<m.first+m.count;j+=3){
                auto at=[&](Id k){return vertices[indices[k]].position;};
                auto a=at(j),u=at(j+1)-a,v=at(j+2)-a,d=toe-a;
                auto n=u.cross(v);
                if(n.z*n.z<.6f*n.dot(n) || std::abs(n.z)<.001f)continue;
                float x=d.cross(v).z/n.z,y=u.cross(d).z/n.z;
                if(x<0 || y<0 || x+y>1)continue;
                float h=a.z+x*u.z+y*v.z;
                if(std::abs(h-base)<range){
                    best={id,(j-m.first)/3,h,(n.z<0?n*(-1.f):n).unit()};
                    range=std::abs(h-base);
                }
            }
        }
        return best;
    }
    float ground(SpatialIndex& spatial,std::vector<Id>& nearby,Vec toe,float base,float scale)const{
        auto hit=support(spatial,nearby,toe,base,4*scale);
        return hit?hit.height:base;
    }
    void reset(std::uint64_t n){
        frame=n;camera={};nodes.clear();vertices.clear();indices.clear();meshes.clear();materials.clear();
        nodes.push_back({Kind::root});
    }
    // Parents precede their children. An editable copy may instance one mesh many times.
    bool resolve(Id i,Transform& out)const{
        out={};
        while(i!=none){
            if(i>=nodes.size())return false;
            auto& node=nodes[i];
            if(!node.enabled || (node.parent!=none && node.parent>=i))return false;
            out=node.local.compose(out);
            i=node.parent;
        }
        return true;
    }
    struct Hit {Id node=none,triangle=none;float distance=INFINITY;Vec point{};};
    // Two-sided picking in world coordinates, independent of the original view.
    // A point projectile travels only the segment covered by one tick.
    // Leave authoritative damage and trigger decisions to the game.
    Hit sweep(Vec from,Vec to)const{
        Vec delta=to-from;
        float length2=delta.dot(delta);
        if(!from.finite() || !to.finite() || !std::isfinite(length2) || length2<=0)return {};
        auto hit=pick(from,delta);
        return hit.distance<=std::sqrt(length2)?hit:Hit{};
    }
    Hit pick(Vec origin,Vec direction)const{
        direction=direction.unit();
        Hit hit;
        for(Id i=0;i<nodes.size();++i){
            Transform t;
            if(nodes[i].mesh>=meshes.size() || !resolve(i,t))continue;
            auto& m=meshes[nodes[i].mesh];
            auto vertex=[&](Id k){return t.point(vertices[indices[k]].position);};
            for(Id j=m.first;j<m.first+m.count;j+=3){
                Vec a=vertex(j),e=vertex(j+1)-a,f=vertex(j+2)-a;
                Vec p=direction.cross(f),s=origin-a,q=s.cross(e);
                float det=e.dot(p);
                if(std::abs(det)<1.e-8f)continue;
                float u=s.dot(p)/det,v=direction.dot(q)/det,d=f.dot(q)/det;
                if(u>=0 && v>=0 && u+v<=1 && d>0 && d<hit.distance)
                    hit={i,(j-m.first)/3,d,origin+direction*d};
            }
        }
        return hit;
    }
    template<class Visit> void visit(const Camera& view,Visit visitMesh)const{
        for(Id i=0;i<nodes.size();++i){
            auto m=nodes[i].mesh;
            Transform t;
            if(m<meshes.size() && resolve(i,t) && view.visible(meshes[m].bounds,t))
                visitMesh(i,t,meshes[m]);
        }
    }
};
// Immutable snapshots can outlive the producer. Retain at most three live frames.
class Exchange {
    mutable std::mutex lock;
    std::shared_ptr<Scene> pool[3],current;
public:
    std::shared_ptr<const Scene> acquire()const{
        std::lock_guard guard(lock);return current;
    }
    Scene* begin(std::uint64_t frame){
        for(auto& s:pool){
            if(!s)s=std::make_shared<Scene>();
            if(s.use_count()==1){s->reset(frame);return s.get();}
        }
        return nullptr;
    }
    void publish(Scene* frame){
        std::lock_guard guard(lock);
        current.reset();
        for(auto& s:pool)if(s.get()==frame){current=s;break;}
    }
};
inline Exchange scenes;
}
