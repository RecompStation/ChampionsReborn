// ISO-free particle extraction and ordering checks. Pass --bench for timings.
#include "ps2/rta_scene.hpp"
#include <cassert>
#include <chrono>

namespace ps2 {
std::uint8_t g_ram[kRamSize],g_spr[kScratchpadSize];
std::uint8_t slow_ld8(std::uint32_t){std::abort();}
std::uint16_t slow_ld16(std::uint32_t){std::abort();}
std::uint32_t slow_ld32(std::uint32_t){std::abort();}
}
using namespace ps2;
using namespace champions::display;

static scene::ParticleInput burst(unsigned pages,unsigned blocks,bool mixed){
    scene::ParticleInput pool;
    pool.table=0x82c490;
    pool.basis[0]=pool.basis[5]=pool.basis[10]=1;
    pool.basis[15]=10;
    pool.count=pages;
    for(unsigned kind=4;kind<=124;kind+=4){
        unsigned d=pool.table+16*kind;
        for(unsigned k=0;k<4;++k){
            store(g_ram+d+32+k*4,8388608.f+kind+k);
            store(g_ram+d+48+k*4,1.f);
        }
        store(g_ram+d+28,20.f);
        store(g_ram+d+16,unsigned(16*kind));
    }
    for(unsigned i=0;i<pages;++i){
        unsigned data=0x10000+4096*i;
        pool.ranges[i]={data,blocks*512,mixed && i%2?1u:0u};
        for(unsigned j=0;j<blocks;++j){
            unsigned b=data+j*512;
            store(g_ram+b+12,0x6d3c0000u);
            for(unsigned n=0;n<30;++n){
                unsigned id=(8*i+j)*30+n;
                auto p=g_ram+b+16+16*n;
                store(p,std::uint16_t(id%500));
                store(p+4,std::uint16_t(id*911%4096));
                store(p+6,std::uint16_t(-10)); // Wrap around the 16-bit clock.
                store(p+8,std::uint16_t(-4096));
                store(p+14,std::uint16_t(4*(1+id%31)));
            }
        }
    }
    return pool;
}

static void checkStatusLight(){
    constexpr unsigned actor=0x200000;
    auto expect=[](float r,float g,float b){
        auto c=scene::statusLight(actor);
        assert(c.x==r && c.y==g && c.z==b);
    };
    expect(0,0,0);
    store(g_ram+actor+152,std::int16_t(-30));
    store(g_ram+actor+154,std::int16_t(180));
    expect(-30,180,0);
    store(g_ram+actor+836,3.f);
    expect(-100,-100,100);
    store(g_ram+actor+844,.5f);
    expect(-50,25,-50);
    store(g_ram+actor+844,0.f);
    store(g_ram+actor+836,.25f);
    expect(-25,-25,25);
    store(g_ram+actor+836,0.f);
    expect(-30,180,0);
    store(g_ram+actor+152,0u);
    store(g_ram+actor+12,32u);
    store(g_ram+actor+552,10.f);
    store(g_ram+skills::marker,skills::magic);
    store(g_ram+skills::effects,actor);
    store(g_ram+skills::effects+16+28,90u);
    expect(-100,-100,100);
    auto frame=std::make_unique<champions::ModelFrame>();
    frame->poses=3;
    frame->entity[0].statusLight=scene::statusLight(actor);
    frame->entity[1].parent=0;
    frame->link();
    assert(frame->entity[1].statusLight.z==100 && frame->entity[2].statusLight.z==0);
    store(g_ram+actor+72,1u);
    expect(0,0,0);
    assert(ld32(skills::effects+16+28)==90);
    store(g_ram+skills::marker,0u);
}

int main(int argc,char** argv){
    checkStatusLight();
    auto image=std::make_shared<Texture>();
    auto& layer=ui::source.pending;
    auto& batch=layer.effects;
    auto draw=[&](const scene::ParticleInput& pool){
        batch.clear();
        layer.emitters.clear();
        scene::particles(pool,image);
    };
    auto pool=burst(3,2,true);
    scene::ParticleStats stats;
    scene::particles(pool,image,&stats);
    assert(stats.slots==180 && stats.sampled==180 && stats.definitions==31);
    assert(batch.size()==180 && layer.emitters.size()==120);
    assert(image.use_count()==181);
    auto expected=batch;
    unsigned light=0;
    for(unsigned i=0;i<batch.size();++i){
        unsigned id=i/60*240+i%60, kind=4*(1+id%31);
        auto& q=batch[i];
        assert(q.image==image && q.additive==(i/60!=1));
        float center=(int(id%500)-10)/10.f;
        unsigned color=0x03020100+0x01010101*(kind+10);
        assert(q.depth==(id*911%4096)/10.f*16.f/65535.f);
        for(unsigned k=0;k<4;++k){
            auto& p=q.p[k];
            assert(p.x==center+(k&1?4:-4) && p.y==(k&2?2:-2));
            assert(p.color==color && p.u==(k&1?kind:0) && !p.v && !p.z);
        }
        if(q.additive){
            auto& e=layer.emitters.at(light++);
            assert(e.x==center && !e.y && e.distance==10 && e.size==4 && e.color==color);
        }
    }
    auto end=std::stable_partition(expected.begin(),expected.end(),[](auto& q){return !q.additive;});
    std::stable_sort(expected.begin(),end,[](auto& a,auto& b){return a.depth<b.depth;});
    orderParticles(batch);
    for(unsigned i=0;i<batch.size();++i){
        assert(batch[i].depth==expected[i].depth && batch[i].additive==expected[i].additive);
        assert(batch[i].p[0].x==expected[i].p[0].x && batch[i].p[0].color==expected[i].p[0].color);
    }
    // Mutate the first definition between draws, invalidate two slots and expire another.
    store(g_ram+pool.table+64+28,30.f);
    auto p=g_ram+pool.ranges[0].data+16;
    store(p+16+14,std::uint16_t(0));
    store(p+32+14,std::uint16_t(128));
    store(p+48+6,std::uint16_t(-257));
    draw(pool);
    assert(batch.size()==177 && batch[0].p[0].x==-7);
    draw(burst(35,8,false));
    assert(batch.size()==8192 && layer.emitters.size()==1024);
    if(argc<2 || std::string_view(argv[1])!="--bench")return 0;
    for(bool mixed:{false,true})for(unsigned pages:{3u,8u,35u}){
        auto input=burst(pages,pages==3?2:8,mixed);
        using Clock=std::chrono::steady_clock;
        unsigned rounds=60000/pages;
        double extract=0,order=0;
        for(unsigned i=0;i<rounds;++i){
            auto start=Clock::now();
            draw(input);
            auto mid=Clock::now();
            orderParticles(batch);
            auto finish=Clock::now();
            extract+=std::chrono::duration<double,std::micro>(mid-start).count();
            order+=std::chrono::duration<double,std::micro>(finish-mid).count();
        }
        std::printf("%s %zu extract %.3f us order %.3f us\n",mixed?"mixed":"additive",batch.size(),extract/rounds,order/rounds);
    }
}
