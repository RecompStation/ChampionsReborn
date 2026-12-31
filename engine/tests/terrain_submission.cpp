// Standalone C++20. Build with -ffp-contract=off and pass --bench for timings.
#include "champions/frame.hpp"
#include <chrono>
#include <random>
#include <string_view>
using namespace champions::display;
using Triangle=champions::render::Triangle;

// Snapshot of the reference implementation. Use the original operations in
// the same order, including signed zero handling and all-or-none rejection.
struct TestFrame : Frame {
    void reference(const Triangle& tri,unsigned tex){
        if(failed || !w || !h)return;
        if(vertices.size()+3>vertexLimit){failed=true;return;}
        for(auto& p:tri.p){
            if(!p.screen.finite() || !std::isfinite(p.u) || !std::isfinite(p.v))return;
        }
        for(auto& p:tri.p){
            float z=std::clamp(p.screen.z/65535.f,0.f,1.f);
            float q=std::max(1.f,p.screen.z-bias);
            float clipW=1.f/q;
            vertices.push_back({(p.screen.x/w-1)*clipW,(1-p.screen.y/h)*clipW,
                z*clipW,clipW,p.u,p.v,std::bit_cast<unsigned>(p.color),tex});
        }
    }
};
static void check(bool ok){if(!ok)std::abort();}
struct Input {Triangle tri;unsigned tex;};
int main(int argc,char** argv){
    std::mt19937 rng(8150);
    std::vector<Input> inputs(18500);
    for(auto& r:inputs){
        r.tex=rng();
        for(auto& p:r.tri.p){
            p.screen={float(int(rng()%750)-40),float(int(rng()%500)-30),float(rng()%70000)};
            p.u=int(rng())/0x1p28f;p.v=int(rng())/0x1p28f;
            for(auto& c:p.color)c=rng();
        }
    }
    TestFrame frames[2];
    auto run=[&](unsigned mode,unsigned prefix=0){
        auto& f=frames[mode];
        f.w=640;f.h=447;f.bias=0.125f;f.failed=false;
        f.vertices.clear();f.vertices.resize(prefix);
        if(mode)for(auto& r:inputs)f.triangle(r.tri,r.tex);
        else for(auto& r:inputs)f.reference(r.tri,r.tex);
    };
    auto verify=[&]{
        auto& a=frames[0];auto& b=frames[1];
        check(a.failed==b.failed && a.vertices.size()==b.vertices.size());
        if(!a.vertices.empty())check(!std::memcmp(a.vertices.data(),b.vertices.data(),a.vertices.size()*sizeof(Vtx)));
    };

    if(argc==2 && std::string_view(argv[1])=="--bench"){
        using Clock=std::chrono::steady_clock;
        double times[2][101];
        for(unsigned i=0;i<101;++i){
            for(unsigned j=0;j<2;++j){
                auto mode=(i+j)%2;
                auto start=Clock::now();
                run(mode);
                times[mode][i]=std::chrono::duration<double,std::micro>(Clock::now()-start).count();
            }
            verify();
        }
        for(auto& t:times)std::sort(t,t+101);
        std::printf("%zu vertices, median us reference %.2f current %.2f\n",
                    frames[0].vertices.size(),times[0][50],times[1][50]);
    }
    for(unsigned prefix:{0u,vertexLimit-6,vertexLimit-2}){
        run(0,prefix);run(1,prefix);verify();
    }
    auto compare=[&](const Input& input){
        frames[0].reference(input.tri,input.tex);
        frames[1].triangle(input.tri,input.tex);
    };
    // Exercise exceptional values, depth clamping, unusual image dimensions
    // and the UV checks independently for each corner. A rejected triangle
    // must never leave a partial vertex sequence.
    Input probe=inputs.front();
    constexpr auto inf=std::numeric_limits<float>::infinity();
    constexpr auto nan=std::numeric_limits<float>::quiet_NaN();
    constexpr auto max=std::numeric_limits<float>::max();
    for(auto& frame:frames){
        frame.vertices.clear();frame.failed=false;frame.w=1920;frame.h=1080;frame.bias=0.5f;
    }
    for(auto& p:probe.tri.p){
        for(float* component:{&p.screen.x,&p.screen.y,&p.screen.z,&p.u,&p.v}){
            float initial=*component;
            for(float f:{nan,inf,-inf,0.f,-0.f,-max,max,0x1p-149f,1.5f,65535.f,65536.f,1920.f,1080.f}){
                *component=f;
                auto before=frames[1].vertices.size();
                compare(probe);verify();
                check(frames[1].vertices.size()==before+(std::isfinite(f)?3:0));
            }
            *component=initial;
        }
    }
    for(float bias:{0.f,-1.f,1.f,3.25f,inf,-inf,nan}){
        for(auto& frame:frames){
            frame.vertices.clear();frame.w=rng();frame.h=rng();frame.bias=bias;
        }
        frames[0].w=frames[1].w;frames[0].h=frames[1].h;
        auto bits=[&]{return std::bit_cast<float>(unsigned(rng()));};
        for(auto& input:inputs){
            for(auto& p:input.tri.p){
                p.screen={bits(),bits(),bits()};p.u=bits();p.v=bits();p.fog=rng();
            }
            compare(input);
        }
        verify();
    }
    std::puts("terrain triangle parity passed");
}
