// No platform, game runtime, graphics API, disc or generated code required.
#include "champions/frame.hpp"
#include <cassert>
#include <cstdio>
using namespace champions::display;
int main(){
    PageMirror atlas;
    std::vector<unsigned> words(80*atlas.page+11,42),device(words.size());
    unsigned writes=0;
    auto upload=[&](std::size_t at,std::size_t size){
        ++writes;std::copy_n(words.data()+at,size,device.data()+at);
    };
    assert(atlas.sync(words,upload)==0 && device==words);
    words[atlas.page]=7;
    assert(atlas.sync(words,upload)==words.size()-atlas.page && words==device);
    writes=0;
    for(unsigned i=0;i<80;i+=2)words[i*atlas.page]++;
    atlas.sync(words,upload);
    assert(writes<=32 && device==words);
    words.resize(45);
    assert(atlas.sync(words,upload)==45);
    words.resize(device.size(),8);
    atlas.sync(words,upload);
    assert(words==device);
    auto rig=std::make_shared<Rig>();
    auto& m=rig->bones[0];
    m[0]=m[5]=m[10]=m[15]=1;
    m[12]=3;
    auto& n=rig->bones[1];
    std::copy_n(m,16,n);
    n[12]=4;
    Influence x{{2,1,0,1},256,127|(128<<8),{0,1,0}};
    // Camera depth lives in W for the unprojected normal.
    m[11]=n[11]=1;
    champions::animation::Four clip{},direction{};
    assert(x.project(rig->bones,clip,direction));
    assert(clip[0]==5*127+6*128 && clip[3]==255 && direction[1]==255);
    float bone[12]{1,0,0,2,0,1,0,0,0,0,1,0};
    float socket[12]{1,0,0,0,1,0,0,0,1,4,0,0},attachment[16];
    engine::render::Socket grip{1};
    std::copy_n(socket,12,grip.local);
    assert(grip.valid(2) && !grip.valid(1));
    grip.compose(m,bone,attachment);
    assert(attachment[12]==9);
    grip.local[0]=-1;
    grip.local[9]=-4;
    grip.compose(m,bone,attachment);
    assert(attachment[12]==1 && attachment[0]==-1);
    grip.local[1]=NAN;
    assert(!grip.valid(2));

    auto mesh=std::make_shared<Geometry>();
    mesh->points={x,x,x};mesh->indices={0,1,2};
    SceneQueue queue;
    queue.submit({mesh,rig},3,6);
    queue.submit({mesh,rig},6,9);
    queue.submit({mesh,rig},12,15);
    Residency gpu;
    gpu.plan(queue,18,320,224);
    assert(gpu.draws.size()==5 && gpu.stream.size()==3);
    assert(gpu.draws[1].instances==2 && gpu.draws[3].instances==1);
    auto at=gpu.draws[1].start;
    assert(gpu.data[at][1]==3 && gpu.data[at+1][1]==6);
    assert(gpu.data[at][0]==gpu.data[at+1][0]);
    gpu.uploaded=96;
    gpu.plan(queue,9,320,224);
    assert(gpu.draws.size()==2 && gpu.stream.size()==3 && gpu.uploaded==96);
    auto invalid=std::make_shared<Geometry>();
    invalid->indices={1,2,3};
    queue.elements.clear();queue.submit({invalid,rig},0,3);
    gpu.plan(queue,3,320,224);
    assert(gpu.draws.size()==1 && !gpu.draws[0].start);
    gpu.reset();
    assert(!gpu.uploaded && gpu.pages.empty());

    auto tex=std::make_shared<Texture>();
    tex->width=tex->height=1;tex->rgba.push_back({255,255,255,255});
    Interface layer;
    Particle p{};
    p.radius=20;p.tint[3]=128;p.velocity[0]=1;
    float basis[16]{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,10};
    p.sample(20,basis,tex,layer);
    assert(layer.emitters.size()==1 && layer.emitters.front().x==2);
    assert(layer.effects.size()==1 && layer.effects.front().additive);
    // A source-over impact keeps the same age-based motion and atlas
    // coordinates but must not become an additive light.
    Particle hit=p;
    hit.additive=false;
    hit.tint[0]=48;hit.fade[0]=-.6f;hit.tint[3]=204;hit.fade[3]=-6.8f;
    hit.radius=900;hit.growth=-22;hit.u[0]=193;hit.u[1]=223;
    Interface impact;
    hit.sample(6,basis,tex,impact);
    assert(impact.emitters.empty() && impact.effects.size()==1);
    auto& q=impact.effects.front();
    assert(!q.additive && q.p[0].u==193 && q.p[3].u==223);
    assert(q.p[0].color==0xa300002c && std::abs(q.p[3].x-77.4f)<.001f);
    hit.sample(31,basis,tex,impact);
    assert(impact.effects.size()==1);
    layer.sprites.push_back({tex,1,-40,-40,0,0,40,40,1,1,100,100,180,180,3});
    layer.sprites.push_back({tex,2,-40,-40,0,0,40,40,1,1,100,100,180,180,0});
    Frame frame;
    frame.w=frame.h=128;
    frame.appendInterface(layer);
    assert(frame.vertices.size()==18 && frame.panelStart==6);
    assert(frame.vertices[6].color==2 && frame.vertices[12].color==1);
    assert(frame.vertices[6].x==100.f/128-1 && frame.offsets.size()==1);
    assert(frame.vertices[6].u==12.f/80);
    std::puts("renderer passed");
}
