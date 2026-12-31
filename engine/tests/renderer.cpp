// No platform, game runtime, graphics API, disc or generated code required.
#include "champions/frame.hpp"
#include <cassert>
#include <cstdio>
using namespace champions::display;
int main(){
    {
        // Field camera and stationary player from a five-seat RTA capture.
        // The first halo should match the native pulse and stay below a
        // foreground character, even though the effect is submitted last.
        const float camera[]={707.7246f,281.8126f,16.86326f,-.417792f,
            740.0717f,-269.4951f,-16.1262f,.399531f,0,-276.2453f,32.93526f,
            -.815981f,4103.852f,-75247.05f,54873.81f,485.0903f};
        auto halo=std::make_shared<Texture>();
        halo->width=halo->height=192;
        std::vector<LayerQuad> out;
        playerMarker(out,halo,camera,142.84245f,-142.14429f,-48,2773,0,0x3a2fb6);
        assert(out.size()==45 && out[0].p[0].color==0x2b3a2fb6);
        assert(std::abs(out[0].depth-.03455f)<.00003f);
        assert(out[0].depth!=out[15].depth);
        assert(out[0].p[0].u==1 && out[0].p[3].v==191);
        playerMarker(out,halo,camera,142.84245f,-142.14429f,-48,2773,4,fifthMarker);
        assert(out.size()==90 && out[45].p[0].color>>24!=43);
        for(auto& sprite:out){
            assert(sprite.image==halo && !sprite.additive);
            assert(sprite.depth>0 && sprite.depth<.05f);
        }
        playerMarker(out,halo,camera,142.84245f,-142.14429f,900,2773,4,fifthMarker);
        assert(out.size()==90);
    }
    {
        // An arrow crossing the end of the ring. Both neighbouring entries
        // are stale, and exactly three points should give two segments.
        std::vector<LayerQuad> out;
        assert(trailCount(127,2)==3 && !trailCount(9,9));
        for(auto direction: {1,-1}){
            auto project=[&](unsigned index,LayerQuad::Corner& p){
                unsigned i=(index+1)&127;
                assert(i<3);
                p.x=20+direction*float(i*6);p.y=10+direction*float(i*8);p.z=.4f;
                return true;
            };
            out.clear();
            projectileTrail(out,{},127,trailCount(127,2),.5f,31,5,project);
            assert(out.size()==2);
            for(unsigned i=0;i<2;++i)for(unsigned j=0;j<2;++j){
                auto& a=out[i].p[2*j];auto& b=out[i].p[2*j+1];
                assert(std::abs((a.x+b.x)/2-(20+direction*int(i+j)*6))<.001f);
                assert(std::abs((a.y+b.y)/2-(10+direction*int(i+j)*8))<.001f);
                assert(a.z==.4f && b.z==.4f);
            }
            out.clear();
            projectileTrail(out,{},127,3,.5f,31,5,[&](unsigned index,LayerQuad::Corner& p){
                return index!=0 && project(index,p);
            });
            assert(out.empty());
        }
    }
    {
        Frame f;
        f.gameplay=f.direct=true;f.world=1;
        for(float x:{-.9f,.5f})for(int i:{0,1,2,2,1,3})
            f.vertices.push_back({x+.3f*(i&1),.9f-.2f*(i>>1),0,1,0,0,0,0x20000000u});
        // A lower centre message crossing the viewport axes must not
        // resize the bar while it is visible.
        for(int i:{0,1,2,2,1,3})
            f.vertices.push_back({-.4f+.8f*(i&1),.3f-.6f*(i>>1),0,1,0,0,0,0x20000000u});
        f.layoutInterface(150,true,2);
        auto wide=f;
        wide.layoutInterface(100,false,0,32.f/9);
        assert(std::abs(wide.vertices[1].x-wide.vertices[0].x-.225f)<.001f);
        assert(std::abs(f.vertices[0].x+.9f)<.001f && std::abs(f.vertices[1].x+.45f)<.001f);
        assert(std::abs(f.vertices[6].x-.35f)<.001f && std::abs(f.vertices[7].x-.8f)<.001f);
        for(auto& v:f.vertices)assert(v.texture==0x2a000000u && std::abs(v.x)<=1 && std::abs(v.y)<=1);
    }
    {
        Frame menu;menu.direct=true;menu.w=320;menu.h=224;
        Interface layer;
        auto small=std::make_shared<Texture>();
        small->width=small->height=4;small->rgba.resize(16);
        Texture hd{8,8,std::vector<champions::render::Pixel>(64,{255,12,34,255})};
        Widget tile{small,0x80808080,-30,-12,0,0,-10,-8,4,2,0,0,640,448};
        layer.sprites.push_back(tile);
        tile.x=-10;tile.X=10;tile.label=true;
        layer.sprites.push_back(tile);
        Frame::UiImages map{{small.get(),&hd}};
        menu.appendInterface(layer,&map);
        assert(menu.sprites==2 && !menu.failed);
        auto page=menu.vertices.front().texture&0xffffffu;
        assert(menu.texels[page]==(8u<<16|8) && menu.texels[page+1]==0xff220cff);
        menu.layoutInterface(125,false,3,16.f/9,true);
        assert((menu.vertices[0].texture&0xff000000u)==0x2e000000u);
        assert((menu.vertices[6].texture&0xff000000u)==0x0c000000u);
        assert(menu.vertices[0].x==menu.vertices[7].x);
        assert(std::abs(menu.vertices[1].x-menu.vertices[0].x-25.f/320)<.00001f);
        Frame fallback;fallback.direct=true;fallback.w=320;fallback.h=224;
        fallback.appendInterface(layer);
        assert(fallback.vertices.front().texture&0x01000000u);
        // An arrow in a font cell still needs field reconstruction,
        // but uses the icon sampler even when HD text is enabled.
        layer.sprites.back().glyphArt=true;
        Frame arrow;arrow.direct=true;arrow.w=320;arrow.h=224;
        arrow.appendInterface(layer);
        arrow.layoutInterface(100,false,3,16.f/9,true);
        assert((arrow.vertices.front().texture&0xff000000u)==0x0d000000u);
    }
    PageMirror atlas;
    std::vector<unsigned> words(80*atlas.page+11,42),device(words.size());
    unsigned writes=0;
    auto upload=[&](std::size_t at,std::size_t size){
        ++writes;std::copy_n(words.data()+at,size,device.data()+at);
    };
    assert(atlas.sync(words,upload)==0 && device==words);
    words[atlas.page]=7;
    assert(atlas.sync(words,upload)==words.size()-1 && words==device);
    writes=0;
    for(unsigned i=0;i<80;i+=2)words[i*atlas.page]++;
    atlas.sync(words,upload);
    assert(writes<=32 && device==words);
    words.resize(45);
    assert(atlas.sync(words,upload)==45);
    words.resize(device.size(),8);
    atlas.sync(words,upload);
    assert(words==device);
    // Exercise the parallel mirror, fragmented writes, odd tail and shrink.
    words.resize(300*atlas.page+7,2);
    device.resize(words.size());
    atlas.sync(words,upload);
    for(unsigned i=0;i<300;i+=2)words[i*atlas.page]++;
    words.back()++;
    writes=0;
    atlas.sync(words,upload);
    assert(writes<=32 && device==words);
    assert(atlas.sync(words,upload)==words.size());
    words.resize(260*atlas.page+3);
    device.resize(words.size());
    words.back()++;
    atlas.sync(words,upload);
    assert(device==words);
    std::vector<unsigned> visits(9000);
    bool caught=false;
    try{
        engine::sharedRanges().overlap(visits.size(),[&](size_t i) noexcept {visits[i]++;},[]{throw 42;});
    }catch(int e){caught=e==42;}
    assert(caught && std::all_of(visits.begin(),visits.end(),[](auto v){return v==1;}));
    engine::sharedRanges().run(visits.size(),[&](size_t i) noexcept {visits[i]++;});
    assert(std::all_of(visits.begin(),visits.end(),[](auto v){return v==2;}));
    auto rig=std::make_shared<Rig>();
    rig->count=2;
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
    assert(at==4*rig->count && gpu.data.size()==at+3);
    assert(gpu.data[at][1]==3 && gpu.data[at+1][1]==6);
    assert(gpu.data[at][0]==gpu.data[at+1][0]);
    gpu.uploaded=96;
    gpu.plan(queue,9,320,224);
    assert(gpu.draws.size()==2 && gpu.stream.size()==3 && gpu.uploaded==96);
    // Cached geometry must not index a bone from the next palette.
    auto shortRig=std::make_shared<Rig>(*rig);shortRig->count=1;
    queue.elements.clear();queue.submit({mesh,shortRig},0,3);
    gpu.plan(queue,3,320,224);
    assert(gpu.draws.size()==1 && !gpu.draws[0].start);
    auto alternate=std::make_shared<Geometry>(*mesh);
    queue.elements.clear();
    queue.submit({mesh,rig},0,3);
    queue.submit({alternate,rig},3,6);
    queue.submit({mesh,rig},6,9);
    gpu.plan(queue,9,320,224);
    assert(gpu.draws.size()==3 && gpu.draws[0].first==gpu.draws[2].first);
    assert(gpu.draws[0].first!=gpu.draws[1].first);
    alternate->texels.resize(3);alternate->texels[2].u=NAN;
    assert(!alternate->seal([](auto&,const auto&){}));
    auto invalid=std::make_shared<Geometry>();
    invalid->indices={1,2,3};
    queue.elements.clear();queue.submit({invalid,rig},0,3);
    gpu.plan(queue,3,320,224);
    assert(gpu.draws.size()==1 && !gpu.draws[0].start);
    gpu.reset();
    assert(!gpu.uploaded && gpu.pages.empty());

    auto tex=std::make_shared<Texture>();
    {
        SceneLayer list;
        Widget bar{};bar.x=-20;bar.y=-180;bar.image=tex;
        list.sprites={bar,bar};list.effects.resize(2);list.prefix={0,1,1};
        assert(list.repeatedLayout(224));
        list.map.resize(2);assert(!list.repeatedLayout(224));
        list.prefix.map=1;assert(list.repeatedLayout(224));
        list.sprites.back().label=true;assert(!list.repeatedLayout(224));
    }
    tex->width=tex->height=1;tex->rgba.push_back({255,255,255,255});
    Interface layer;
    Particle p{};
    p.radius=20;p.tint[3]=128;p.velocity[0]=1;
    float basis[16]{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,10};
    p.sample(20,basis,tex,layer);
    assert(layer.emitters.size()==1 && layer.emitters.front().x==2);
    assert(layer.effects.size()==1 && layer.effects.front().additive);
    Interface edge;
    Particle distant=p;
    distant.origin[0]=7000;
    distant.sample(0,basis,tex,edge);
    assert(edge.emitters.size()==1 && edge.effects.empty());
    distant.origin[0]=6410;
    distant.sample(0,basis,tex,edge);
    assert(edge.effects.size()==1);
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
    {
        // Reverse map order, shared pages, then a page switch and return.
        Interface grid;
        auto other=std::make_shared<Texture>(*tex);
        for(unsigned i=0;i<4;++i){
            auto& tile=grid.map.emplace_back();
            tile.image=i==1?other:tex;
            for(unsigned k=0;k<4;++k)tile.p[k]={48.f,-16.f,0,0,10*i+k};
        }
        Frame map;
        map.w=map.h=128;
        map.appendInterface(grid);
        assert(map.mapEnd==24 && map.offsets.size()==2);
        constexpr unsigned order[]={0,1,2,2,1,3};
        for(unsigned i=0;i<24;++i){
            assert(map.vertices[i].color==10*(3-i/6)+order[i%6]);
            assert((map.vertices[i].texture==map.vertices[0].texture)==(i/6!=2));
        }
        // Full map spans the center, lower and left portions of the screen.
        grid.map.resize(1);
        for(auto& p:grid.map[0].p){p.x=-32;p.y=16;}
        grid.mapMode(0);
        Frame full;
        full.w=full.h=128;
        full.gameplay=full.direct=true;
        full.appendInterface(grid);
        assert(full.mapEnd==6);
        full.layoutInterface(150,false);
        assert(full.vertices[0].x==-.375f && full.vertices[0].y==-.1875f);
        grid.mapMode(1);
        assert(grid.mapPreset==1 && !grid.map.empty());
        grid.mapMode(2);
        assert(grid.map.empty());
    }
    using Surface=engine::render::gpu::Surface;
    assert(Surface::needsEdge(Surface::coverage(Surface::Coverage::high)));
    assert(!Surface::needsEdge(Surface::coverage(Surface::Coverage::belowReference)));
    assert(!Surface::needsEdge(Surface::coverage(Surface::Coverage::low)));
    LayerQuad particles[4]{};
    particles[0].depth=.8f;particles[1].additive=true;
    particles[2].depth=particles[3].depth=.2f;
    particles[2].p[0].color=9;
    orderParticles(particles);
    assert(particles[0].p[0].color==9 && particles[2].depth==.8f && particles[3].additive);
    auto count=layer.effects.size();
    p.tint[1]=NAN;p.sample(1,basis,tex,layer);
    assert(layer.effects.size()==count);
    Frame old,next;
    old.direct=next.direct=old.gameplay=next.gameplay=true;
    old.world=next.world=old.zone=next.zone=next.detached=1;
    old.tick=100;next.tick=101;
    old.coverage=Frame::hud|Frame::automap|Frame::overlays;
    {
        SceneLayer input;
        input.serial=input.detached=1;
        old.w=next.w=640;old.h=next.h=224;
        auto defer=[&]{return old.deferLayers(input,640,224,101,0,1);};
        assert(defer());
        input.map.emplace_back();
        assert(defer());
        input.authoredEffects=1;
        assert(!defer());
        input.map.clear();
        assert(defer());
        input.dropped=1;assert(!defer());input.dropped=0;
        input.outputHeight=509;assert(!defer());input.outputHeight=0;
        assert(!old.deferLayers(input,640,224,102,0,1));
        assert(!old.deferLayers(input,640,224,101,1,1));
        assert(!old.deferLayers(input,640,224,101,0,2));
        assert(!old.deferLayers(input,512,256,101,0,1));
        input.sprites.push_back({tex,1,-500,-200,0,0,-420,-160,1,1,0,0,1280,448,0});
        assert(!defer()); // A hidden automap alone is legal.
        auto& fade=input.sprites.front();
        fade.x=-640;fade.y=-224;fade.X=640;fade.Y=224;
        unsigned mask;
        assert(!Frame::readLayers(input,640,224,mask) && !defer());
    }
    for(auto incomplete:{0u,unsigned(Frame::automap),unsigned(Frame::overlays)}){
        next.coverage=incomplete;
        assert(next.splitAfter(old));
    }
    next.coverage=Frame::hud|Frame::overlays;assert(!next.splitAfter(old));
    next.coverage=Frame::overlays;old.coverage=Frame::hud|Frame::overlays;
    assert(!next.splitAfter(old));
    next.coverage=0;next.epoch=1;assert(!next.splitAfter(old));
    next.epoch=0;next.zone=2;assert(!next.splitAfter(old));
    next.zone=1;next.tick=102;assert(!next.splitAfter(old));
    next.tick=101;next.gameplay=false;assert(!next.splitAfter(old));
    champions::EntitySet live;
    live.begin(1,100,2);auto id=live.observe(42,7);live.finish();
    live.begin(1,101,3);assert(live.observe(42,7)!=id);
    std::puts("renderer passed");
}
