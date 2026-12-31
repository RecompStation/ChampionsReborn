// Standalone C++20 with -ffp-contract=off. Pass --bench for a synthetic
// projection and strip scratch benchmark. The fidelity checks always run.
#include "ps2/rta_live.hpp"
#include <chrono>
#include <random>
#include <string_view>

using Vertex=champions::display::Influence;
using Rig=champions::display::Rig;
using Four=Vertex::Four;
using ps2::live::Draw;

static void check(bool ok){
    if(!ok)std::abort();
}

// Independent reference for the original ordered scalar projection.
template<class Bone>
static bool scalar(const Vertex& v,Bone bone,Four& p,Four& d,unsigned forward=3){
    p={};d={};
    for(unsigned shift=0;shift<32;shift+=8){
        unsigned w=(v.weights>>shift)&255;
        if(!w)continue;
        unsigned id=(v.joints>>shift)&255;
        if(id>=64)return false;
        const auto m=bone(id);
        Four axis{},scale{},normal{v.normal.x,v.normal.y,v.normal.z,0};
        for(unsigned j=0;j<4;j++)for(unsigned k=0;k<4;k++){
            float x=m[4*j+k];
            p[k]+=x*(v.point[j]*w);
            if(j<3 && (k<2 || k==forward)){
                axis[k]+=normal[j]*x;
                scale[k]+=x*x;
            }
        }
        for(unsigned k:{0u,1u,forward}){
            if(!(scale[k]>0))return false;
            d[k]+=axis[k]*w/std::sqrt(scale[k]);
        }
    }
    if(forward==2){d[3]=d[2];d[2]=0;}
    return true;
}

static void compare(const Vertex& v,const Rig& rig){
    Four p,d,q,e;
    auto same=[&]{return !std::memcmp(&p,&q,sizeof p) && !std::memcmp(&d,&e,sizeof d);};
    bool valid=scalar(v,[&](unsigned i){return rig.bones[i];},p,d);
    check(valid==v.project(rig.bones,q,e));
    if(valid)check(same());
    bool accepted=v.accepts(rig.count);
    check(accepted==(v.requiredJoints()<=rig.count));
    check((accepted && valid)==v.project(rig,q,e));
    if(accepted && valid)check(same());
    std::array<float,16> matrix;
    std::copy_n(rig.bones[0],16,matrix.begin());
    for(unsigned forward:{3u,2u}){
        if(forward==2)matrix[3]=matrix[7]=matrix[11]=0;
        valid=scalar(v,[&](unsigned){return matrix.data();},p,d,forward);
        check(valid==v.rigid(matrix,q,e));
        if(valid)check(same());
    }
}

// Consume active positions, directions and fixed-point depth. Ignore unused
// slots when a shorter strip follows a longer one, as ActorBatch does.
static std::uint64_t consume(const Draw& draw){
    std::uint64_t hash=0;
    for(unsigned i=0;i<draw.projected.slots;++i){
        hash=hash*31+std::bit_cast<unsigned>(draw.projected.clip[i][1]);
        hash=hash*31+std::bit_cast<unsigned>(draw.normals[i][3]);
        hash=hash*31+draw.coords[i][2];
    }
    return hash;
}

enum class Path {scalar, packed, reused, checked, combined};
template<Path path>
static std::uint64_t strips(const std::vector<Vertex>& vertices,const Rig& rig){
    Draw draw{};
    std::uint64_t result=0;
    for(unsigned start=0;start<vertices.size();){
        if constexpr(path==Path::scalar || path==Path::packed)draw=Draw{};
        draw.kind=1;
        draw.projected.slots=std::min<unsigned>(3+(start*23)%81,vertices.size()-start);
        for(unsigned j=0;j<draw.projected.slots;j++){
            auto& v=vertices[start++];
            auto& p=draw.projected.clip[j];
            auto& d=draw.normals[j];
            if constexpr(path==Path::scalar)check(scalar(v,[&](unsigned i){return rig.bones[i];},p,d));
            else if constexpr(path==Path::checked)check(v.accepts(rig.count) && v.project(rig.bones,p,d));
            else if constexpr(path==Path::combined)check(v.project(rig,p,d));
            else check(v.project(rig.bones,p,d));
        }
        check(draw.projectStrip(true,true));
        result=result*37+consume(draw);
    }
    return result;
}

int main(int argc,char** argv){
    std::mt19937 random(3167);
    std::uniform_real_distribution<float> value(-128.f,128.f);
    Rig rig;
    rig.count=64;
    for(auto& bone:rig.bones)for(unsigned i=0;i<16;i++)
        bone[i]=value(random)*(i%4==2?0x1p46f:1.f);
    std::vector<Vertex> vertices(65536);
    for(auto& v:vertices){
        v.point={value(random),value(random),value(random),1};
        v.normal={value(random),value(random),value(random)};
        v.joints=random()&0x3f3f3f3fu;
        constexpr unsigned weights[]={255,255,255,0x40bf,0x40bf,0x40506f,0x407f0040,0x3020406f};
        v.weights=weights[random()%std::size(weights)];
        compare(v,rig);
    }
    Rig changed=rig;
    auto probe=vertices[0];
    for(unsigned count=0;count<=64;++count){
        changed.count=count;
        for(unsigned i=0;i<1024;++i)compare(vertices[i],changed);
    }
    // Re-sealing must track the new palette requirement, including unused
    // out-of-range indices and empty influences in any vertex.
    engine::render::IndexedMesh<Vertex> mesh;
    mesh.points.resize(3,probe);
    mesh.texels.resize(3);
    mesh.indices={0,1,2};
    auto seal=[&]{
        check(mesh.seal([](auto& key,const auto& v){key.add(v.joints);key.add(v.weights);}));
        return mesh.requiredJoints;
    };
    for(auto& v:mesh.points){v.joints=0xff3fff00;v.weights=0x7f0080;}
    check(seal()==64);
    mesh.points[1].weights=0;
    check(seal()>64);
    for(auto& v:mesh.points)v.weights=255;
    check(seal()==1);
    probe.joints=0xff000000;
    for(auto weight:{0u,255u,0xff000000u}){
        probe.weights=weight;
        compare(probe,changed);
    }
    probe.weights=255;
    changed.bones[0][2]=0x1p80f; // Z squared would overflow in perspective.
    compare(probe,changed);
    changed.bones[0][0]=changed.bones[0][4]=changed.bones[0][8]=0;
    compare(probe,changed);
    changed.bones[0][0]=std::numeric_limits<float>::quiet_NaN();
    compare(probe,changed);
    const auto modes=std::array{strips<Path::scalar>,strips<Path::packed>,strips<Path::reused>,
                                strips<Path::checked>,strips<Path::combined>};
    const auto expected=modes[0](vertices,rig);
    for(auto f:modes)check(expected==f(vertices,rig));
    std::puts("weighted projection and strip fidelity passed");
    if(argc!=2 || std::string_view(argv[1])!="--bench")return 0;
    using Clock=std::chrono::steady_clock;
    std::array<std::array<double,31>,modes.size()> timings;
    for(unsigned i=0;i<timings[0].size();i++)for(unsigned j=0;j<modes.size();j++){
        unsigned mode=(j+i)%modes.size();
        auto begin=Clock::now();
        check(modes[mode](vertices,rig)==expected);
        timings[mode][i]=std::chrono::duration<double,std::nano>(Clock::now()-begin).count()/vertices.size();
    }
    for(auto& times:timings)std::sort(times.begin(),times.end());
    std::printf("median ns/vertex scalar %.2f packed %.2f packed+reuse %.2f checked %.2f combined %.2f\n",
                timings[0][15],timings[1][15],timings[2][15],timings[3][15],timings[4][15]);
}
