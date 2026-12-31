// Differential check for the native animated strip upload. Compile with C++20.
#include "champions/frame.hpp"
#include <chrono>
#include <random>
#include <string_view>
using namespace champions::display;

struct Actor {
    struct Corner {unsigned z; bool restart; float clip[4];} corners[84];
    unsigned count;
    bool sky;
};
struct Input {
    Actor actor;
    struct Attribute {float u,v;std::array<std::uint8_t,4> color;} data[84];
    unsigned tex;
};

template<bool batched> static void submit(Frame& frame,const Input& input){
    const auto& actor=input.actor;
    auto attributes=[&](unsigned i){
        auto a=input.data[i];
        a.u/=127.f;a.v/=256.f;
        return a;
    };
    if constexpr(batched)frame.actorStrip(actor,input.tex,attributes);
    else for(unsigned i=2;i<actor.count;++i){
        if(actor.corners[i].restart)continue;
        unsigned slots[]={i-2+(i&1),i-1-(i&1),i};
        champions::render::Triangle tri{};
        for(unsigned k=0;k<3;k++){
            auto [u,v,color]=attributes(slots[k]);
            tri.p[k]={{0,0,float(actor.corners[slots[k]].z)},u,v,color,255};
        }
        frame.actorTriangle(tri,input.tex,actor,slots);
    }
}

int main(int argc,char** argv){
    std::mt19937 rng(4381);
    std::vector<Input> inputs(1024);
    for(auto& input:inputs){
        auto& a=input.actor;
        a.sky=rng()%5==0;
        a.count=3+rng()%81;
        input.tex=rng();
        for(unsigned i=0;i<a.count;i++){
            auto& c=a.corners[i];
            c.z=rng()%65536;
            c.restart=rng()%8==0;
            for(auto& x:c.clip)x=int(rng())/512.f;
            auto& attr=input.data[i];
            attr.u=float(rng()%4096);attr.v=float(rng()%4096);
            for(auto& x:attr.color)x=std::uint8_t(rng());
        }
    }
    Frame frames[2];
    auto run=[&](unsigned mode,unsigned prefix){
        auto& f=frames[mode];
        f.w=640;f.h=448;f.failed=false;
        f.vertices.clear();f.vertices.resize(prefix);f.edges.clear();
        for(auto& input:inputs){
            if(mode)submit<true>(f,input);
            else submit<false>(f,input);
        }
    };
    auto verify=[&]{
        auto& a=frames[0];auto& b=frames[1];
        if(a.failed!=b.failed || a.vertices.size()!=b.vertices.size() ||
           a.edges.size()!=b.edges.size() ||
           std::memcmp(a.vertices.data(),b.vertices.data(),a.vertices.size()*sizeof(Vtx)))std::abort();
        for(unsigned i=0;i<a.edges.size();++i)
            if(a.edges[i].depth!=b.edges[i].depth || a.edges[i].first!=b.edges[i].first)std::abort();
    };
    for(unsigned prefix:{vertexLimit-7,0u}){
        run(0,prefix);run(1,prefix);verify();
    }
    std::puts("actor strip parity passed");
    if(argc!=2 || std::string_view(argv[1])!="--bench")return 0;
    using Clock=std::chrono::steady_clock;
    double times[2][51];
    for(unsigned i=0;i<51;++i){
        for(unsigned j=0;j<2;++j){
            auto mode=(i+j)%2;
            auto start=Clock::now();
            run(mode,0);
            times[mode][i]=std::chrono::duration<double,std::micro>(Clock::now()-start).count();
        }
        verify();
    }
    for(auto& t:times)std::sort(t,t+51);
    std::printf("%zu vertices, median us triangle %.2f strip %.2f\n",
                frames[0].vertices.size(),times[0][25],times[1][25]);
}
