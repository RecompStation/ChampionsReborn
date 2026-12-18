#pragma once
// Renderer-neutral scene. No guest memory, platform or graphics API dependencies.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace champions {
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
struct Material {Id texture,width,height;bool cutout;Id combine{};bool textureAlpha{};};
struct Mesh {Id first,count,material;Bounds bounds;Id source{};};
enum class Kind:Id {root,surface,player,enemy};
constexpr Id none=~Id{};
struct Node {
    Kind kind;
    Id parent=none,mesh=none,slot=none,model=none;
    Transform local{};
    bool enabled=true;
};
struct Scene {
    std::uint64_t frame{};
    Camera camera;
    std::vector<Node> nodes;
    std::vector<Vertex> vertices;
    std::vector<Id> indices;
    std::vector<Mesh> meshes;
    std::vector<Material> materials;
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
