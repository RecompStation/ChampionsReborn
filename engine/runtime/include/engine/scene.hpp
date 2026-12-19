#pragma once
#include "mesh.hpp"
#include "preview.hpp"
#include <memory>
#include <limits>
#include <utility>
#include <unordered_map>

namespace engine::render {
// Column-major, column vectors. Camera is the complete world-to-clip map.
using Matrix = std::array<float,16>;
inline constexpr Matrix identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
inline Matrix compose(const Matrix& a,const Matrix& b){
    Matrix result{};
    for(unsigned c=0;c<4;++c)for(unsigned r=0;r<4;++r){
        // Add the camera origin before local offsets to keep rounding
        // consistent with translated static geometry at raster boundaries.
        result[4*c+r]=a[r+12]*b[4*c+3]+a[r]*b[4*c]+a[r+4]*b[4*c+1]+a[r+8]*b[4*c+2];
    }
    return result;
}
struct Handle {
    unsigned slot=~0u;
    std::uint64_t generation{};
    bool operator==(const Handle&)const=default;
};

// Handles are local to one scene. Visibility and submission order never
// determine lifetime. Removing a parent removes its entire subtree.
class Scene {
    struct Node {
        Handle parent{};
        Matrix local=identity;
        std::uint64_t generation{};
        unsigned slot=~0u;
        std::uint64_t asset{};
        std::shared_ptr<const EvaluatedPose> pose{};
        bool visible=true;
    };
    std::vector<Node> nodes;
    std::vector<unsigned> freeSlots;
    std::uint64_t serial{};
public:
    enum class Change {spawn,hidden,shown,despawn};
    struct Event {Change change; Handle entity,parent;};
    // Optional synchronous observer. Events contain scene-local values only.
    // Listeners must not mutate the scene during notification.
    using Observer=void(*)(Event);
    Observer observer{};
    bool visibility(Handle h,bool visible){
        if(!valid(h))return false;
        auto& node=nodes[h.slot];
        if(node.visible!=visible){
            node.visible=visible;
            if(observer)observer({visible?Change::shown:Change::hidden,h,node.parent});
        }
        return true;
    }
    bool valid(Handle h)const{
        return h.generation && h.slot<nodes.size() && nodes[h.slot].generation==h.generation;
    }
    Handle spawn(Handle parent={}){
        if((parent!=Handle{} && !valid(parent)) || serial==UINT64_MAX)return {};
        unsigned i;
        if(freeSlots.empty()){
            if(nodes.size()>=~0u)return {};
            i=unsigned(nodes.size());nodes.emplace_back();
        }else{i=freeSlots.back();freeSlots.pop_back();}
        nodes[i]={parent,identity,++serial};
        if(observer)observer({Change::spawn,{i,serial},parent});
        return {i,serial};
    }
    bool reparent(Handle child,Handle parent){
        if(!valid(child))return false;
        for(auto p=parent;p!=Handle{};p=nodes[p.slot].parent)
            if(!valid(p) || p==child)return false;
        auto& node=nodes[child.slot];
        if(node.slot!=~0u)return false; // Managed children are owner-specific.
        node.parent=parent;
        return true;
    }
    Handle parent(Handle h)const{return valid(h)?nodes[h.slot].parent:Handle{};}
    // A complete visible roster replaces only this owner's managed children.
    // Omit the call for a hidden owner. Never infer destruction from culling.
    struct Binding {unsigned slot;std::uint64_t asset;};
    bool sync(Handle owner,std::span<const Binding> bindings){
        if(!valid(owner))return false;
        for(std::size_t i=0;i<bindings.size();++i){
            if(bindings[i].slot==~0u || !bindings[i].asset)return false;
            for(std::size_t j=0;j<i;++j)if(bindings[j].slot==bindings[i].slot)return false;
        }
        for(unsigned i=0;i<nodes.size();++i){
            auto& n=nodes[i];
            if(n.parent!=owner || n.slot==~0u)continue;
            if(std::none_of(bindings.begin(),bindings.end(),[&](auto b){
                return b.slot==n.slot && b.asset==n.asset;
            }))despawn({i,n.generation});
        }
        for(auto b:bindings)if(!valid(child(owner,b.slot))){
            auto h=spawn(owner);
            if(!valid(h))return false;
            nodes[h.slot].slot=b.slot;
            nodes[h.slot].asset=b.asset;
        }
        return true;
    }
    Handle child(Handle owner,unsigned slot)const{
        if(valid(owner) && slot!=~0u)for(unsigned i=0;i<nodes.size();++i)
            if(nodes[i].parent==owner && nodes[i].slot==slot)return {i,nodes[i].generation};
        return {};
    }
    bool evaluate(Handle h,std::shared_ptr<const EvaluatedPose> pose){
        if(!valid(h) || (pose && !pose->valid()))return false;
        nodes[h.slot].pose=std::move(pose);
        return true;
    }
    bool transform(Handle h,const Matrix& local){
        if(!valid(h))return false;
        for(auto f:local)if(!std::isfinite(f))return false;
        nodes[h.slot].local=local;
        return true;
    }
    bool despawn(Handle h){
        if(!valid(h))return false;
        // Iterative traversal also handles deep attachment chains.
        const auto first=freeSlots.size();
        freeSlots.push_back(h.slot);
        for(auto j=first;j<freeSlots.size();++j){
            auto index=freeSlots[j];
            Handle dead{index,nodes[index].generation};
            if(observer)observer({Change::despawn,dead,nodes[index].parent});
            nodes[index]={};
            for(unsigned i=0;i<nodes.size();++i)
                if(nodes[i].generation && nodes[i].parent==dead)freeSlots.push_back(i);
        }
        return true;
    }
    void clear(){
        if(observer)for(unsigned i=0;i<nodes.size();++i)if(nodes[i].generation)
            observer({Change::despawn,{i,nodes[i].generation},nodes[i].parent});
        nodes.clear();freeSlots.clear();
    } // Keep generations across reloads.

    // Producers issue opaque lifetime IDs, independent of pool indices and
    // draw order. A missing draw alone never releases a resource or handle.
    using Registry=std::unordered_map<std::uint64_t,Handle>;
    Handle acquire(Registry& registry,std::uint64_t id){
        if(!id)return {};
        auto& h=registry[id];
        if(!valid(h))h=spawn();
        return h;
    }
    void reconcile(Registry& registry,std::span<const std::uint64_t> live,
                   std::span<const std::uint64_t> visible){
        // Both lists are sorted by the producer. Ignore incomplete ordering
        // rather than retiring an unrelated generation.
        if(!std::is_sorted(live.begin(),live.end()) || !std::is_sorted(visible.begin(),visible.end()))return;
        std::erase_if(registry,[&](const auto& pair){
            if(!valid(pair.second))return true;
            if(!std::binary_search(live.begin(),live.end(),pair.first)){
                despawn(pair.second);
                return true;
            }
            visibility(pair.second,std::binary_search(visible.begin(),visible.end(),pair.first));
            return false;
        });
    }

    template<class Vertex> struct Submission {
        Handle entity;
        std::shared_ptr<const IndexedMesh<Vertex>> mesh;
        Id material; // Index in the consumer's immutable resource table.
        // Rigid roots may already have a final transform from an external
        // motion provider. Do not apply the camera a second time.
        bool projected=false;
    };
    template<class Vertex> struct Snapshot {
        struct Draw : Submission<Vertex> {
            Matrix clip;
            Handle parent;
            std::shared_ptr<const EvaluatedPose> pose;
            // The same rigid vertex stage can feed a software or GPU backend.
            template<class Sink> bool project(Sink sink)const{
                for(unsigned i=0;i<this->mesh->points.size();++i){
                    std::array<float,4> position{},normal{};
                    auto& v=this->mesh->points[i];
                    if(pose){
                        if(!v.accepts(pose->count) || !v.project(pose->bones,position,normal))return false;
                    }else if(!v.rigid(clip,position,normal))return false;
                    sink(i,position,normal);
                }
                return true;
            }
        };
        PreviewLight light;
        std::vector<Draw> draws;
    };
    template<class Vertex>
    std::shared_ptr<const Snapshot<Vertex>> freeze(std::span<const Submission<Vertex>> list,
                                                  const Matrix& camera,PreviewLight light={})const{
        for(float v:camera)if(!std::isfinite(v))return {};
        auto frame=std::make_shared<Snapshot<Vertex>>();
        frame->light=light;
        frame->draws.reserve(list.size());
        for(auto& item:list){
            if(!valid(item.entity) || !item.mesh || !item.mesh->identity ||
               item.mesh->points.empty() || item.mesh->points.size()!=item.mesh->texels.size())return {};
            auto& node=nodes[item.entity.slot];
            bool hidden=!node.visible;
            for(auto p=node.parent;!hidden && p!=Handle{};p=nodes[p.slot].parent)
                hidden=!nodes[p.slot].visible;
            if(hidden)continue;
            // Evaluated poses include the parent and view already. An attachment
            // can carry its own evaluated socket matrix in another palette.
            if(node.pose){
                frame->draws.push_back({item,identity,node.parent,node.pose});
                continue;
            }
            Matrix world=node.local;
            for(auto p=node.parent;p!=Handle{};p=nodes[p.slot].parent)
                world=compose(nodes[p.slot].local,world);
            if(item.projected && node.parent!=Handle{})return {};
            auto clip=item.projected?world:compose(camera,world);
            for(float v:clip)if(!std::isfinite(v))return {};
            frame->draws.push_back({item,clip,node.parent,{}});
        }
        return frame;
    }
};
}
