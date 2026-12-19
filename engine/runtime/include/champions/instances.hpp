#pragma once
#include "animation.hpp"
#include <unordered_map>
#include <bit>
#include <cstring>

namespace champions::display {
// Match complete pages, including disjoint unchanged regions after a
// changing palette. Merge neighbouring writes and bound driver calls.
template<class T> struct BufferMirror {
    static constexpr std::size_t page=16384/sizeof(T);
    std::vector<T> prior;
    template<class Write> std::size_t sync(const std::vector<T>& words,Write write){
        const auto end=words.size(),common=std::min(prior.size(),end);
        prior.resize(end);
        std::size_t start=end,sent=0,writes=0;
        auto flush=[&](std::size_t limit){
            if(start>=limit)return;
            const auto count=limit-start;
            write(start,count);
            std::memcpy(prior.data()+start,words.data()+start,count*sizeof(T));
            sent+=count;++writes;start=end;
        };
        for(std::size_t i=0;i<end;i+=page){
            auto n=std::min(page,end-i);
            if(i+n<=common && !std::memcmp(prior.data()+i,words.data()+i,n*sizeof(T))){
                flush(i);
            }else if(start==end){
                start=i;
                if(writes==31 || i>=common)break;
            }
        }
        flush(end);
        return end-sent;
    }
};
using PageMirror=BufferMirror<unsigned>;
struct Influence {
    animation::Four point{};
    unsigned joints{},weights{};
    Vec normal{};
    bool project(const float (&bones)[64][16],animation::Four& clip,animation::Four& direction)const{
        clip={};direction={};
        for(unsigned shift=0;shift<32;shift+=8){
            unsigned weight=(weights>>shift)&255;
            if(!weight)continue;
            unsigned id=(joints>>shift)&255;
            if(id>=64)return false;
            animation::Four axis{},scale{},n{normal.x,normal.y,normal.z,0};
            for(unsigned j=0;j<4;j++){
                auto row=bones[id]+4*j;
                for(unsigned k=0;k<4;k++){
                    clip[k]+=row[k]*(point[j]*weight);
                    if(j<3 && k!=2){
                        axis[k]+=n[j]*row[k];
                        scale[k]+=row[k]*row[k];
                    }
                }
            }
            for(int k:{0,1,3}){
                if(!(scale[k]>0))return false;
                direction[k]+=axis[k]*weight/std::sqrt(scale[k]);
            }
        }
        return true;
    }
};
struct Rig {alignas(16) float bones[64][16]{};};
struct Geometry {
    std::vector<Influence> points;
    std::vector<unsigned> indices;
};
struct Instance {
    std::shared_ptr<const Geometry> mesh;
    std::shared_ptr<const Rig> pose;
};
struct SceneQueue {
    struct Component {Instance model;unsigned first;};
    std::vector<Component> elements;
    void submit(const Instance& model,unsigned first,unsigned end){
        if(!model.mesh || !model.pose || first>=end || model.mesh->indices.size()!=end-first)return;
        elements.push_back({model,first});
    }
};
// Immutable triangle data is resident across frames. Hold a strong reference
// for each key so unloading an archive can never alias a reused address.
struct Residency {
    struct Vertex {animation::Four point;unsigned joints,weights,pad[2];};
    static_assert(sizeof(Vertex)==32);
    struct Page {std::shared_ptr<const Geometry> owner;unsigned offset;};
    std::unordered_map<const Geometry*,Page> pages;
    std::vector<Vertex> stream;
    struct Range {unsigned first,count,instances,start;};
    std::vector<Range> draws;
    using Word=std::array<unsigned,4>;
    std::vector<Word> data;
    unsigned uploaded{},instanceCount{};
    void reset(){stream.clear();pages.clear();uploaded=0;}
    void plan(const SceneQueue& queue,unsigned stop,unsigned w,unsigned h){
        draws.clear();data.clear();instanceCount=0;
        if(!stop || !w || !h)return;
        unsigned cursor=0;
        if(stream.size()+stop>2*1024*1024)reset();
        std::unordered_map<const Rig*,unsigned> palettes;
        std::unordered_map<const Geometry*,unsigned> groups;
        std::vector<std::vector<Word>> records;
        auto ordinary=[&](unsigned end){
            if(end>cursor){
                draws.push_back({cursor,end-cursor,1,0});
                groups.clear();
            }
        };
        for(auto& item:queue.elements){
            auto& mesh=item.model.mesh;
            auto count=unsigned(mesh->indices.size());
            if(item.first<cursor || item.first>=stop || count>stop-item.first)continue;
            // A malformed mesh remains in the ordinary vertex range.
            if(!pages.contains(mesh.get()) && std::any_of(mesh->indices.begin(),mesh->indices.end(),
               [&](auto slot){return slot>=mesh->points.size();}))continue;
            ordinary(item.first);
            cursor=item.first+count;
            auto [page,add]=pages.try_emplace(mesh.get(),Page{mesh,unsigned(stream.size())});
            if(add)for(unsigned slot:mesh->indices){
                auto& p=mesh->points[slot];
                stream.push_back({p.point,p.joints,p.weights,{}});
            }
            auto [pose,fresh]=palettes.try_emplace(item.model.pose.get(),unsigned(data.size()));
            if(fresh)for(auto& m:item.model.pose->bones)for(unsigned j=0;j<16;j+=4){
                animation::Four row{m[j]/w,-m[j+1]/h,std::ldexp(m[j+2],-46)/65535.f,m[j+3]};
                data.push_back(std::bit_cast<Word>(row));
            }
            auto [group,first]=groups.try_emplace(mesh.get(),unsigned(draws.size()));
            if(first){
                records.resize(draws.size()+1);
                draws.push_back({page->second.offset,count,0,1});
            }
            records[group->second].push_back({pose->second,item.first,page->second.offset,count});
        }
        ordinary(stop);
        for(unsigned i=0;i<draws.size();++i)if(draws[i].start){
            draws[i].start=unsigned(data.size());
            draws[i].instances=unsigned(records[i].size());
            instanceCount+=draws[i].instances;
            data.insert(data.end(),records[i].begin(),records[i].end());
        }
    }
};
}
