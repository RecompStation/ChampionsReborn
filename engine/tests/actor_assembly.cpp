// ISO-free C++20 test. Use RTA_TERRAIN_PASS=native-only for the native
// projection path. Define ACTOR_REFERENCE only with the pre-cache headers
// when comparing --bench timings on the same compiler and inputs.
#include "ps2/rta_live.hpp"
#include <chrono>
#include <cstdio>
#include <random>
#include <string_view>

using namespace ps2::live;
using Geometry=champions::display::Geometry;

static void check(bool ok){
    if(!ok)std::abort();
}

struct Sample {
    Strip strip;
    Draw pose;
    Geometry mesh;
#ifndef ACTOR_REFERENCE
    ActorBatch::Topology topology;
#endif
    bool assemble(ActorBatch& batch,const Bank& files)const{
#ifdef ACTOR_REFERENCE
        return batch.assemble(strip,pose,30,files,&mesh,0);
#else
        return batch.assemble(strip,pose,30,files,&mesh,0,&topology);
#endif
    }
    void verify(const ActorBatch& batch)const{
        check(batch.count==strip.slots && batch.kind==pose.kind && batch.stride==pose.stride);
        check(batch.key==pose.projected.key && !batch.material && !batch.sky);
        bool triangle[84]{};
        for(unsigned j=2;j<mesh.indices.size();j+=3)triangle[mesh.indices[j]]=true;
        for(unsigned i=0;i<batch.count;++i){
            auto& c=batch.corners[i];
            check(c.restart!=triangle[i] && c.u==strip.uv[i][0] && c.v==strip.uv[i][1]);
            check(c.x==pose.coords[i][0] && c.y==pose.coords[i][1] && c.z==pose.coords[i][2]);
            auto n=pose.normals[i];
            auto unit=champions::Vec{n[0],n[1],n[3]}.unit();
            check(c.normal[0]==std::int8_t(127*unit.x) && c.normal[1]==std::int8_t(127*unit.y) &&
                  c.normal[2]==std::int8_t(127*unit.z));
            if(ps2::mesh::nativeFrame){
                auto clip=pose.projected.clip[i];
                clip[2]*=0x1p-46f;
                check(!std::memcmp(c.clip,clip.data(),sizeof c.clip));
            }
        }
    }
};

int main(int argc,char** argv){
    Bank files;
    files.gear.emplace_back()[20]=128;
    std::mt19937 rng(54321);
    std::uniform_real_distribution<float> value(-200.f,200.f);
    std::vector<Sample> samples(768);
    unsigned total=0;
    ActorBatch reused;
    for(auto& s:samples){
        auto& strip=s.strip;
        auto& pose=s.pose;
        auto& mesh=s.mesh;
        strip.slots=3+rng()%81;
        total+=strip.slots;
        pose.kind=1;pose.stride=3;pose.projected.slots=strip.slots;
        mesh.points.resize(strip.slots);
        mesh.texels.resize(strip.slots);
        for(unsigned i=0;i<strip.slots;++i){
            if(i>=2 && (i==2 || rng()%8))mesh.indices.insert(mesh.indices.end(),{i-2+(i&1),i-1-(i&1),i});
            for(auto& c:strip.uv[i])c=rng();
            for(auto& c:pose.coords[i])c=rng();
            for(auto& f:pose.projected.clip[i])f=value(rng);
            pose.projected.clip[i][2]*=0x1p46f;
            for(auto& f:pose.normals[i])f=value(rng);
        }
        check(mesh.seal([](auto&,const auto&){}));
#ifndef ACTOR_REFERENCE
        check(s.topology.prepare(mesh));
#endif
        check(pose.projectStrip(true,true) && s.assemble(reused,files));
        s.verify(reused);
        // Changing a pose must update the batch even when the mesh is shared.
        pose.projected.clip[0][0]*=-1;
        pose.normals[1]={};
        check(s.assemble(reused,files));
        s.verify(reused);
    }
    auto probe=samples.front();
    check(probe.strip.slots>=4);
    // A different sealed mesh with the same vertex count must ignore the
    // previous topology. Unsealed or damaged indices still require bounds checks.
    probe.mesh.indices={2,1,3};
    check(probe.mesh.seal([](auto&,const auto&){}));
    check(probe.assemble(reused,files));
    probe.verify(reused);
    probe.mesh.identity=0;
    probe.mesh.indices.back()=probe.strip.slots;
    check(!probe.assemble(reused,files));
#ifndef ACTOR_REFERENCE
    check(!probe.topology.prepare(probe.mesh) && !probe.topology.identity);
#endif
    probe=samples.front();
    probe.strip.location=128;
    check(!probe.assemble(reused,files));
    if(ps2::mesh::nativeFrame){
        probe=samples.front();
        probe.pose.projected.clip[0][1]=std::numeric_limits<float>::infinity();
        check(!probe.assemble(reused,files));
    }
    std::puts("actor assembly fidelity passed");
    if(argc!=2 || std::string_view(argv[1])!="--bench")return 0;
    using Clock=std::chrono::steady_clock;
    std::vector<ActorBatch> out(samples.size());
    std::array<double,151> times;
    for(auto& t:times){
        auto begin=Clock::now();
        for(unsigned i=0;i<samples.size();++i)check(samples[i].assemble(out[i],files));
        t=std::chrono::duration<double,std::nano>(Clock::now()-begin).count()/total;
    }
    for(unsigned i=0;i<samples.size();++i)samples[i].verify(out[i]);
    std::sort(times.begin(),times.end());
    std::printf("%s %u vertices %.3f ns per vertex\n",
                ps2::mesh::nativeFrame?"native":"legacy",total,times[times.size()/2]);
}
