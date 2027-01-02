// Standalone C++20. Optional argument contains length-prefixed ANM streams.
#include "champions/animation.hpp"
#include "champions/render.hpp"
#include "champions/content.hpp"
#include "champions/motion.hpp"
#include "champions/platform.hpp"
#include "champions/entities.hpp"
#include "champions/heightfield.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
using namespace champions;
using namespace champions::animation;

int main(int argc,char** argv){
    {
        using namespace engine::render;
        Pixel texels[1]={{1,2,3,4}};
        Image slots[2]={{},{1,1,texels}};
        Material refs[3]={{1,1,1,false},{0,1,1,false},{1,2,1,false}};
        MaterialBindings bindings{7,refs,slots};
        assert(bindings.resident(0) && bindings.image(0).rgba.data()==texels);
        assert(!bindings.resident(1) && !bindings.resident(2) && !bindings.resident(3));
        auto key=ContentKey::texture(slots[1]);
        auto copy=texels[0];
        assert(key==ContentKey::texture({1,1,{&copy,1}}));
        copy[3]++;
        assert(key!=ContentKey::texture({1,1,{&copy,1}}));
        IndexedMesh<unsigned> triangle;
        triangle.points={1,2,3};triangle.indices={0,1,2};
        auto encode=[](auto& h,unsigned v){h.add(v);};
        assert(!triangle.seal(encode));
        triangle.texels.resize(3);
        assert(triangle.seal(encode));
        triangle.indices[2]=3;
        assert(!triangle.seal(encode) && !triangle.identity);
        slots[1]={};
        assert(!bindings.resident(0));
    }
    {
        HeightField field;
        field.columns=field.rows=1;field.inverseCell=.01f;
        field.starts={0,1};field.indices={0};
        field.patches.push_back({0,0,7,7,0,0,1,0,0,false,0,0,2,2,0});
        field.heights={-1,2,3,20};
        engine::HeightField<> unitGrid;
        unitGrid.columns=unitGrid.rows=1;unitGrid.inverseCell=.1f;
        unitGrid.starts={0,1};unitGrid.indices={0};
        unitGrid.patches.push_back({0,0,2,2,0,0,1,0,0,false,0,0,2,2,0});
        unitGrid.heights={-7,12,9,21};
        assert(unitGrid.highest(1,0)==12 && unitGrid.support(0,0,0,.5f)==-7);
        // Two floors at the same XY. Both translated radius routines
        // select the upper one exactly when the foot can step up to it.
        HeightField stacked;
        stacked.columns=stacked.rows=1;stacked.inverseCell=.00625f;
        stacked.starts={0,2};stacked.indices={0,1};stacked.heights.resize(64);
        for(int z:{0,32})stacked.patches.push_back({0,0,32,32,0,0,1,0,z,false,0,0,8,8,0});
        auto floorAt=[&](float z){return stacked.floorAt(16,16,z,6);};
        assert(!floorAt(-13) && floorAt(-12)==0 && floorAt(0)==0);
        assert(floorAt(19.99f)==0 && floorAt(20)==32 && floorAt(32)==32 && floorAt(50)==32);
        assert(stacked.highest(16,16)==32 && !stacked.support(16,16,32,0));
        assert(field.highest(0,0)==-1 && field.highest(7,7)==20);
        assert(field.nearbyHeight(7,7,2,4)==2 && field.nearbyHeight(7,7,16,4)==20);
        assert(!field.highest(8,7) && !field.highest(NAN,0));
        field.patches[0].mirrored=true;field.patches[0].v=-1;
        assert(field.highest(0,3)==-1);
        assert(HeightField::product(32767,std::bit_cast<float>(0x38000100u))<1);
        // Compare round-toward-zero with the former nextafter path on
        // both sides of binary32 boundaries, including signed underflow.
        for(double sign:{-1.,1.})for(double value:{0.,0x1.8p-150,0x1.ffffffp-127,
                0x1.fffffffep-1,0x1.000003p0,0x1.ffffffp127,0x1p128}){
            double input=sign*value;
            float ref=float(input);
            if(std::abs(ref)>value)ref=std::nextafter(ref,0.f);
            assert(std::bit_cast<unsigned>(TerrainPrecision::convert(input))==std::bit_cast<unsigned>(ref));
        }
    }
    {
        display::Frame a;
        a.world=1;a.direct=true;a.zone=7;a.w=640;a.h=448;
        a.vertices.assign(3,display::Vtx{0,0,0,1,0,0,0,0});
        a.track(81,0);a.interfaceStart=3;a.vertices.push_back(a.vertices.front());
        auto b=a;b.tick=1;
        b.vertices[0].x=.1f;b.vertices[3].x=.25f;
        display::MotionHistory history;
        history.prepare(a,b,1,120,false);
        assert(history.advance(1));
        assert(!history.advance(100) && history.advance(8341667));
        auto& mid=history.sample(b);
        assert(std::abs(mid[0].x-.05f)<.001f && mid[3].x==.25f);
        assert(history.advance(40000000) && !history.advance(50000000));
        assert(history.sample(b)[0].x==.1f);
        unsigned pictures=0;
        for(unsigned i=0;i<50;++i){
            auto now=1ull+i*20000000ull;
            history.prepare(a,b,now,120,true);
            while(history.due && history.due<now+20000000){
                bool advanced=history.advance(history.due);
                assert(advanced);
                ++pictures;
            }
        }
        assert(pictures==120);
        auto reject=[&]{history.prepare(a,b,1,120,true);assert(!history.advance(11000000));};
        b.zone++;reject();b.zone--;
        b.epoch++;reject();b.epoch--;
        b.tick++;reject();b.tick--;
        b.motion.push_back(b.motion.front());reject();b.motion.pop_back();
        b.motion.front().key++;reject();b.motion.front().key--;
        b.vertices[0].u=1;reject();b.vertices[0].u=0;
        b.vertices[0].x=.8f;reject();
        // Layout operates on full menu quads after the map range.
        b.mapEnd=b.panelStart=3;
        b.vertices.resize(3);
        for(unsigned corner:{0u,1u,2u,0u,2u,3u})
            b.vertices.push_back({corner==0 || corner==3?.25f:-.25f,corner<2?.1f:-.1f,0,1,0,0,0,0x20000000u});
        b.layoutInterface(80,true);
        assert(b.vertices[0].x==.8f && std::abs(b.vertices[3].x-.2f)<.001f);
        assert(b.vertices[3].texture==0x22000000u);
    }
    {
        using namespace champions::platform;
        for(bool pal:{false,true}){
            auto rate=TickRate::video(pal);
            std::uint64_t cycles=0;
            for(unsigned i=0;i<rate.numerator;i++){
                auto length=rate.duration(i,294912000);
                assert(length==rate.duration(i+rate.numerator*100ull,294912000));
                cycles+=length;
            }
            assert(cycles==294912000ull*rate.denominator);
            SimulationClock clock;
            std::uint64_t now=clock.next(1,1000000,pal);
            for(int i=0;i<(pal?50:60000);i++)now=clock.next(now,1000000,pal);
            assert(std::abs(double(now)-1-(pal?1000000:1001000000))<=1);
            assert(clock.next(now+500000,1000000,pal)==now+500000);
        }
        PadSample pad{0xabcd,{0,89,142,255},8,225,true};
        unsigned char wire[8];
        pad.encode(wire);
        assert(wire[0]==0xcd && wire[1]==0xab && PadSample::decode(wire)==pad);
        for(unsigned mask=0;mask<16;mask++){
            StereoRoute route{bool(mask&1),bool(mask&2),bool(mask&4),bool(mask&8)};
            StereoRoute::Pair dry[3]{},wet[3]{};
            std::int32_t source[]={-32768,0,32767};
            route.block(dry,wet,source,-32768,16384);
            for(unsigned i=0;i<3;i++){
                int l=-source[i],r=source[i]>>1;
                route.sample(dry[i],wet[i],l,r);
                assert(dry[i][0]==(mask&1?2*l:0) && dry[i][1]==(mask&2?2*r:0));
                assert(wet[i][0]==(mask&4?2*l:0) && wet[i][1]==(mask&8?2*r:0));
            }
        }
        StereoStream stream;
        std::uint8_t bytes[64]{};
        bytes[2]=0x21;bytes[18]=0x43;bytes[33]=bytes[49]=7;
        std::int16_t samples[56];
        assert(stream.open(bytes,16) && stream.frames==28);
        assert(stream.read({samples,2})==1 && samples[0]==4096 && samples[1]==12288);
        assert(stream.read(samples)==27 && samples[0]==8192 && samples[1]==16384);
        assert(!stream.read(samples));
        bytes[49]=0;
        assert(!stream.open(bytes,16) && !stream.read(samples));
        bytes[33]=bytes[49]=0;
        assert(!stream.open(bytes,16));
        assert(stream.open(bytes,16,true) && stream.frames==56);
        bytes[33]=bytes[49]=1;
        assert(!stream.open(bytes,16,true));
        StereoMix mix;
        std::int16_t result[28];
        mix.add(30000,-32000);mix.add(5000,-1000);mix.store(result);
        assert(result[0]==32767 && result[1]==-32768);
        constexpr int f[][2]={{0,0},{60,0},{115,-52},{98,-55},{122,-60}};
        std::int32_t a=0,b=0,x=0,y=0;
        std::uint32_t seed=71;
        for(int header=0;header<256;header++){
            std::uint16_t words[7];
            for(auto& w:words)w=(seed=seed*1664525+1013904223)>>16;
            decodeVag(header,words,result,a,b);
            auto coeff=f[std::min(header>>4,4)];
            for(int i=0;i<28;i++){
                int n=std::int16_t(((words[i/4]>>((i%4)*4))&15)<<12)>>(header&15);
                n+=(x*coeff[0]+y*coeff[1]+32)>>6;
                y=x;x=std::clamp(n,-32768,32767);
                assert(result[i]==x);
            }
            assert(a==x && b==y);
        }
    }
    {
        Scene world;
        SpatialIndex tree;
        std::vector<Id> ids;
        for(float z:{0.f,3.f}){
            Mesh m{Id(world.indices.size()),3};
            for(auto p:{Vec{0,0,z},Vec{4,0,z+1},Vec{0,4,z}}){
                m.bounds.add(p);world.indices.push_back(Id(world.vertices.size()));
                world.vertices.push_back({p});
            }
            world.meshes.push_back(m);
        }
        assert(world.ground(tree,ids,{1,1,0},3,1)==3.25f);
        assert(world.ground(tree,ids,{1,1,0},0,1)==.25f);
        assert(world.ground(tree,ids,{3,3,0},2,1)==2);
        auto floor=world.support(tree,ids,{1,1,0},.25f,1);
        assert(floor && floor.mesh==0 && floor.normal.z>.96f);
        assert(!world.support(tree,ids,{1,1,0},1.5f,.5f));
        assert(!world.support(tree,ids,{NAN,1,0},0,1));
        world.nodes.push_back({Kind::surface,none,0});
        world.nodes.push_back({Kind::surface,none,1});
        assert(world.sweep({1,1,5},{1,1,4}).node==none);
        assert(world.sweep({1,1,5},{1,1,5}).node==none);
        assert(world.sweep({1,1,5},{1,1,0}).point.z==3.25f);
        assert(world.sweep({1,1,0},{1,1,5}).point.z==.25f);
        Rig::Local state[2]{},layer[2]{};
        layer[0].t[0]=5;layer[1].t[1]=2;
        Rig::blend(state,layer,2,0,1,true,true);
        layer[1].t[1]=4;
        Rig::blend(state,layer,2,2,1,false,false);
        assert(state[0].t[0]==0 && state[1].t[1]==2);
        ModelFrame frame{};
        frame.poses=3;
        frame.classify(0,EntityKind::prop);
        frame.identity[0]=7;
        frame.link();
        assert(frame.entity[1].parent==none && !frame.owner(1));
        std::uint8_t packet[1616]{};
        const auto white=appearanceSample(packet);
        for(unsigned pos:{26,28,36,148,308,1268})packet[pos]=42;
        assert(appearanceSample(packet)==white);
        packet[224]=12;
        assert(appearanceSample(packet)!=white);
        static_assert(inventorySlot(1,1,~0u)==0);
        static_assert(inventorySlot(2,3,0)==0 && inventorySlot(2,3,1)==1);
        static_assert(inventorySlot(2,1,1)==4 && inventorySlot(2,3,~0u)==4);
        static_assert(inventorySlot(4,15,3)==3 && inventorySlot(3,15,3)==4);
        static_assert(inventorySlot(5,15,0)==4);
        engine::render::PreviewClock seats[4];
        // Even identical characters must have independent animation epochs.
        assert(seats[inventorySlot(2,3,0)].sample(11,100,.5f,10)==0);
        assert(seats[inventorySlot(2,3,1)].sample(11,101,.5f,10)==0);
        assert(seats[0].sample(11,101,.5f,10)==.5f);
        assert(seats[1].sample(11,102,.5f,10)==.5f);
        engine::render::PreviewClock previewClock;
        assert(previewClock.sample(3,100,.5f,2)==0);
        assert(previewClock.sample(3,101,.5f,2)==.5f);
        assert(previewClock.sample(3,101,.5f,2)==.5f);
        assert(previewClock.sample(3,104,.5f,2)==0);
        assert(previewClock.sample(4,105,.5f,2)==0);
        assert(previewClock.sample(4,10,.5f,2)==0);
        frame.entity[0].previewLight={{.5f,.5f,.5f},{.5f,.5f,.5f},{0,0,-1},true};
        frame.classify(1,EntityKind::equipment,0);
        frame.link();
        assert(frame.owner(2)==7);
        auto light=frame.entity[2].previewLight;
        assert(light.enabled && light.shade(0,0,-1)[0]==1 && light.shade(0,0,1)[0]==.5f);
        assert(frame.entity[2].parent==0);
        ModelFrame::portrait(frame.pose[0].base,640,224);
        assert(frame.pose[0].base[12]==320 && frame.pose[0].base[15]==1);
    }
    {
        display::MaterialLibrary library;
        library.cache[1].rgba.resize(1);
        library.lastUse[1]=1;
        library.residentPixels=1;
        library.previewMaterials=true;
        library.reserveActor(4u<<20);
        assert(library.cache.contains(1));
        library.previewMaterials=false;
        library.reserveActor(4u<<20);
        assert(library.cache.empty() && !library.residentPixels);
    }
    for(unsigned height:{224u,256u}){
        auto image=std::make_shared<display::Texture>();
        image->width=8;image->height=8;image->rgba.resize(64);
        display::Widget even{image,0,0,8,0,0,16,16,8,4};
        auto odd=even;
        odd.y+=2;odd.Y+=2;odd.v+=4.25f;odd.V+=4.25f;
        assert(even.progressive() && odd.progressive());
        assert(even.y==odd.y && even.Y==odd.Y && even.v==odd.v && even.V==odd.V);
        assert(!even.progressive());
        auto pal=std::make_shared<display::Texture>();
        pal->height=77;
        display::Widget tile{pal,0,0,-140,0,38,152,-63,76,76.5f};
        auto alt=tile;alt.v=.25f;alt.V=38.75f;
        assert(tile.progressive() && alt.progressive());
        assert(tile.y==alt.y && tile.v==alt.v && tile.V==77 && alt.V==77);
        // Half-open panel seams from the US and PAL field layouts.
        auto edge=std::make_shared<display::Texture>();
        edge->width=edge->height=16;
        auto center=std::make_shared<display::Texture>();
        center->width=128;center->height=64;
        for(bool oddField:{false,true}){
            const float seam=height==224?170.f:192.f;
            const float gap=height==224?1.f:5.f;
            const unsigned end=unsigned(height+seam+gap+1);
            const float v=oddField?0.f:32.25f;
            const float y=seam+(oddField?0.f:2.f);
            display::Widget fill{center,0x40000000,0,y,0,v,256,y+64,128,v+32,0,0,384,end};
            assert(fill.progressive());
            std::vector<display::Widget> borders;
            for(int x=0;x<64;x+=32){
                float u=oddField?0.f:8.25f;
                borders.push_back({edge,fill.color,float(x),y-16,0,u,float(x+32),y,16,u+8,0,0,2048,2048});
                u=oddField?8.f:.25f;
                auto row=seam+gap+1;
                borders.push_back({edge,fill.color,float(x),row,0,u,float(x+32),row+16,16,u+8,0,0,2048,2048});
            }
            auto check=[&](unsigned expected){
                auto q=fill;
                display::Interface::clipPanelFill(q,borders,320,height);
                assert(q.bottom==expected);
            };
            check(end-1);
            // Main-menu highlight: tinted modulation and a possible
            // second overlapping scanline after field reconstruction.
            fill.color=0x300000ff;
            for(auto& tile:borders)tile.color=fill.color;
            check(end-1);
            ++fill.bottom;
            check(end-1);
            fill.label=true;check(end+1);fill.label=false;
            ++fill.bottom;check(end+2);
            fill.bottom=end;
            borders.back().layer=1;check(end);
            borders.back().layer=0;borders.back().color=0x20000000;check(end);
            borders.pop_back();check(end);
        }
        display::Interface hover;
        hover.sprites.push_back(even);
        for(int i=0;i<100;i++){
            auto shadow=even;
            shadow.x+=i%10;shadow.X+=i%10;
            shadow.y+=i/10;shadow.Y+=i/10;
            hover.sprites.push_back(shadow);
        }
        hover.sprites.push_back(odd);hover.sprites.back().layer=3;
        // Inventory and shop stencils can both clip one pixel before
        // the base item. The first stencil must not become another icon.
        auto clipped=hover;
        clipped.sprites.front().right=1280;
        for(unsigned i=1;i<=100;i++)clipped.sprites[i].right=1278;
        clipped.compactHighlights(true);
        assert(clipped.sprites.size()==3 && clipped.sprites.front().x==even.x);
        assert(clipped.sprites[1].color==0x40000000u);
        hover.compactHighlights(true);
        assert(hover.sprites.size()==3 && hover.sprites.back().layer==3);
        assert(hover.sprites[1].color==0x40000000u);
        // Shop hover has alternating interlaced rows, without a turntable.
        for(int field:{0,1}){
            display::Interface shop;
            auto icon=even;
            icon.layer=5;icon.right=1280;icon.color=0x80808080;
            shop.sprites.push_back(icon);
            for(int row=0;row<10;row++)for(int col=0;col<10;col++){
                auto copy=icon;copy.right=1278;
                int x=height==224?2*col-10:2*((4*col+3)/5)-8;
                int y=2*((row+field)/2)-4-2*field;
                copy.x+=x;copy.X+=x;copy.y+=y;copy.Y+=y;
                copy.v+=4*(row%2);copy.V+=4*(row%2);
                shop.sprites.push_back(copy);
            }
            auto broken=shop;
            broken.sprites[45].label=true;
            broken.compactHighlights(false);
            assert(broken.sprites.size()==101);
            shop.sprites.push_back(odd);
            shop.compactHighlights(false);
            assert(shop.sprites.size()==3 && shop.sprites[0].color==icon.color);
            assert(shop.sprites[1].x==icon.x+2 && shop.sprites[1].color==0x40000000u);
            assert(shop.sprites[1].right==1278 && shop.sprites[0].right==1280);
            assert(shop.sprites.back().layer==odd.layer);
        }
        display::Interface ui;
        float h=float(height);
        ui.sprites.push_back({image,0,-640,-h,0,0,0,h,8,8,0,0,1280,2*height});
        assert(!ui.turntable(640,h));
        ui.sprites.push_back({image,0,0,-h,0,0,640,h,8,8,0,0,1280,2*height});
        assert(ui.turntable(640,h));
        ui.sprites.push_back({image,0,0.125f,1.125f,2,2,24,36,6,6,0,0,1280,2*height,1,true});
        display::Frame frame;
        frame.w=640;frame.h=height;frame.actors=1;
        frame.appendInterface(ui);
        assert(frame.sprites==3 && frame.foreground==12 && frame.vertices.size()==18);
        assert(frame.vertices[12].x==0 && frame.vertices[12].u==2.5f/8);
        assert(frame.vertices[14].v==5.5f/8);
        ui.sprites[1].layer=1;
        assert(!ui.turntable(640,h));
        assert(!ui.merchantBackdrop(640,h));
        const float width=height==224 ? 640.f : 512.f;
        auto art=std::make_shared<display::Texture>();
        art->width=unsigned(width)/2;
        // A packed grid overlaps the arch by one source texel. Fade
        // only that strip, preserving the remainder of both panels.
        display::Interface inventory;
        art->height=2*height;
        art->rgba.resize(art->width*art->height);
        auto backingTile=[&](float x){
            inventory.sprites.push_back({art,0x80808080u,x,-h,0,0,x+width,h,width/2,h,
                                         0,0,unsigned(width*2),2*height});
        };
        backingTile(-width);backingTile(-2);
        display::Frame joined;
        joined.w=unsigned(width);joined.h=height;joined.actors=1;joined.direct=true;
        joined.appendInterface(inventory);
        assert(joined.vertices.size()==18 && joined.foreground==18);
        assert(joined.vertices[6].x==joined.vertices[0].x && joined.vertices[8].x==0);
        assert(joined.vertices[6].color==0x80808080u && joined.vertices[8].color==0x00808080u);
        assert(joined.vertices[14].x==joined.vertices[6].x);
        display::Interface merchant;
        const float top=height==224 ? -113.f : -130.f;
        const float rows=height==224 ? 416.f : 475.f;
        merchant.sprites.push_back({art,0,-width,top,0,0,0,top+rows,width/2,rows});
        assert(!merchant.merchantBackdrop(width,h));
        merchant.sprites.push_back({art,0,0,-h,0,0,width,h,width/2,2*h});
        assert(!merchant.merchantBackdrop(width,h));
        merchant.sprites.back().layer=1;
        assert(merchant.merchantBackdrop(width,h) && !merchant.turntable(width,h));
    }
    Sway sway;
    Rig chain;
    chain.bones.resize(3);
    chain.bones[1].parent=0;chain.bones[2].parent=1;
    Transform links[3]{};
    assert(sway.apply(1,1,{},{1,0,0},1.f/60,chain,links,1));
    assert(sway.apply(1,2,{2,0,0},{1,0,0},1.f/60,chain,links,1));
    assert(sway.bend!=0 && links[2].rigid());
    assert(sway.apply(2,3,{},{1,0,0},1.f/60,chain,links,1) && sway.bend==0);
    Vec bent;
    assert(bend({0,0,2},{1,0,1},{0,0,0},{0,0,.5f},bent));
    assert(std::abs(bent.z-1.25f)<.0001f && bent.x>1);
    assert(!bend({0,0,2},{1,0,1},{0,0,0},{0,0,-5},bent));
    display::PresentationClock clock;
    assert(clock.select(100,1,3,60));
    assert(!clock.select(500,2,2,60));
    assert(clock.select(600,3,1,60));
    assert(clock.select(700,1,3,50));
    assert(clock.select(20000700,2,3,50));
    assert(clock.skipped==1);
    float view[16]={1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    assert(visibleInView({{-1,-1,1},{1,1,2}},view,640,224));
    assert(!visibleInView({{700,0,1},{701,1,2}},view,640,224));
    EntitySet visible;
    visible.begin(1,1);auto stable=visible.observe(1,7);visible.finish();
    visible.begin(1,2);visible.retain(1,7);visible.retain(2,7);visible.finish();
    assert(visible.items.size()==1);
    visible.begin(1,3);assert(visible.observe(1,7)==stable);visible.finish();
    visible.begin(1,4);visible.retain(1,8);visible.finish();
    assert(visible.items.empty());
    {
        using Layer=display::SceneLayer;
        display::Interface menu;
        auto atlas=std::make_shared<assets::Texture>();
        display::Widget glyphs[2]{};
        glyphs[1].x=4;
        assert(!menu.text(glyphs,{}));
        assert(menu.text(glyphs,atlas) && menu.sprites[1].label);
        assert(menu.sprites[1].image==atlas && menu.sprites[1].x==4);
        {
            display::Interface results;
            // Captured US Arena Wave 1 title and bonus line (first glyphs).
            // Shadow and ink are eight horizontal units apart, four vertically.
            auto smallAtlas=std::make_shared<assets::Texture>();
            results.sprites={
                {atlas,0x80000000,-112,-118,160,321.25f,-26,-84,203,338.25f,0,0,2048,2048,6,true},
                {atlas,0x80345e82,-120,-122,160,321.25f,-34,-88,203,338.25f,0,0,2048,2048,6,true},
                {smallAtlas,0x80000000,-262,120,25,130.25f,-226,142,43,141.25f,0,0,2048,2048,6,true},
                {smallAtlas,0x80345e82,-270,116,25,130.25f,-234,138,43,141.25f,0,0,2048,2048,6,true}
            };
            results.orderArenaText();
            for(unsigned i:{0u,2u}){
                assert(results.sprites[i].color==0x80345e82);
                assert(results.sprites[i+1].color==0x80000000);
            }
            display::Widget letter{};
            letter.image=atlas;letter.label=true;letter.color=0x8040a0ff;
            letter.X=20;letter.Y=24;letter.U=20;letter.V=12;
            auto second=letter;
            second.x+=21;second.X+=21;second.u+=20;second.U+=20;
            auto shadow=[](display::Widget q){
                q.color=0x80000000;q.x+=3;q.X+=3;q.y+=3;q.Y+=3;
                return q;
            };
            results.sprites={shadow(letter),shadow(second),letter,second};
            results.orderArenaText();
            assert(results.sprites[0].color==letter.color && results.sprites[1].color==second.color);
            assert(results.sprites[2].color==0x80000000 && results.sprites[3].x==24);
            for(unsigned kind=0;kind<6;++kind){
                auto other=shadow(letter);
                if(kind==0)other.label=false;
                if(kind==1)other.layer++;
                if(kind==2)other.u++;
                if(kind==3)other.right++;
                if(kind==4)other.x+=20;
                if(kind==5)other.image=std::make_shared<assets::Texture>();
                results.sprites={other,letter};
                results.orderArenaText();
                assert(results.sprites.front().color==other.color);
            }
            results.sprites={letter,shadow(letter),shadow(second),second};
            results.orderArenaText();
            assert(results.sprites[0].color==letter.color && results.sprites[2].color==second.color);
        }
        menu.sprites.resize(8191);
        assert(!menu.text(glyphs,atlas) && menu.sprites.size()==8191);
        auto box=std::make_unique<display::FrameMailbox<Layer>>();
        Layer layer{};
        for(unsigned i=1;i<=9;i++){
            layer.outputHeight=i;
            auto serial=box->publish(layer);
            assert(serial==i && !layer.outputHeight);
        }
        assert(!box->take(1).serial);
        assert(box->take(9).outputHeight==9);
        assert(!box->take(9).serial);
    }
    EntitySet ids;
    ids.begin(5,10);
    auto first=ids.observe(12,17);
    ids.finish();ids.begin(5,11);
    assert(ids.observe(12,17)==first && ids.observe(12,18)!=first);
    ids.finish();ids.begin(5,12);ids.finish();
    assert(ids.items.empty());
    ids.begin(6,13);assert(ids.observe(12,17)!=first);
    ids.begin(6,7);assert(ids.items.empty());
    // Release and same-model reuse without a missing render frame.
    EntitySet pool;
    pool.begin(1,1);
    auto old=pool.observe(42,7);
    auto survivor=pool.observe(43,7);
    pool.finish();
    assert(pool.invalidate(42)==old && !pool.invalidate(42));
    pool.begin(1,2);
    auto replacement=pool.observe(42,7);
    pool.retain(43,7);
    pool.finish();
    assert(replacement!=old && pool.observe(43,7)==survivor);
    assert(pool.invalidate(42)==replacement && pool.observe(42,7)!=replacement);
    pool.begin(2,3);
    assert(pool.observe(43,7)!=survivor);
    SpatialIndex index;
    std::vector<Mesh> meshes;
    std::vector<Id> found,expected;
    Camera camera{{},1,1};
    for(int i=-100;i<100;++i){
        Mesh mesh{};
        mesh.bounds.add({float(i),-4,8});mesh.bounds.add({float(i+1),6,10});
        if(camera.visible(mesh.bounds,{}))expected.push_back(Id(meshes.size()));
        meshes.push_back(mesh);
    }
    index.query(meshes,[&](auto box){return camera.visible(box,{});},found);
    assert(found==expected);
    Scene s;
    s.reset(0);
    s.camera={{},1,1};
    s.vertices={{{-1,-1,1},0,0,{128,128,128,255}},{{1,-1,1},1,0,{128,128,128,255}},
                {{0,1,1},0,1,{128,128,128,255}}};
    s.indices={0,1,2};
    s.materials={{0,1,1,true,0,true},{1,1,1,false,1,false}};
    s.meshes={{0,3,0,{}},{0,3,1,{}}};
    for(auto& m:s.meshes)for(auto& v:s.vertices)m.bounds.add(v.position);
    s.nodes.push_back({Kind::surface,0,0});
    s.nodes.push_back({Kind::surface,0,1});
    s.nodes.back().local.origin.z=1;
    render::Target target(16,16);
    render::Pixel front{0,255,0,128},back{255,0,0,255};
    render::Image maps[]={{1,1,{&front,1}},{1,1,{&back,1}}};
    target.draw(s,s.camera,maps);
    assert(target.pixels[136]==render::Pixel({0,255,0,255}));
    front[3]=0;
    target.draw(s,s.camera,maps);
    assert(target.pixels[136]==back);
    s.nodes.back().enabled=false;
    s.vertices[0].position.z=-1;
    s.meshes[0].bounds.add(s.vertices[0].position);
    front[3]=128;
    target.draw(s,s.camera,maps);
    assert(target.pixels[136][1]==255);
    Rig rig;
    std::array<Transform,64> palette;
    assert(!rig.load({}) && !rig.evaluate(0,palette));
    rig.frames=4;
    rig.bones.resize(2);
    rig.bones[1].parent=0;
    rig.bones[1].translation.value={0,1,0,0};
    rig.bones[0].rotation.value={1,0,0,1};
    rig.keys.push_back({0,0,true,{2,0,0,0}});
    assert(rig.evaluate(1.5f,palette));
    Skin skin;
    Vec v;
    assert(skin.add(0,85) && !skin.deform({},palette,v));
    assert(skin.add(1,170) && !skin.add(2,1) && skin.deform({},palette,v));
    assert(std::abs(v.x-7.f/3)<1.e-5f);
    if(argc==2){
        std::ifstream in(argv[1],std::ios::binary);
        unsigned n,count=0;
        while(in.read(reinterpret_cast<char*>(&n),4)){
            assert(n && n<=16777216);
            std::vector<std::uint8_t> buf(n);
            in.read(reinterpret_cast<char*>(buf.data()),n);
            if(!in || !rig.load(buf)){std::cerr<<"Invalid clip "<<count<<"\n";return 1;}
            content::Clip clip;
            assert(clip.identify(buf,0));
            content::Blob stored;
            clip.store(stored,rig);
            Rig cached;
            assert(clip.restore(stored,cached));
            stored.cursor=0;
            stored.bytes.pop_back();
            assert(!clip.restore(stored,cached));
            for(float time:{0.f,rig.frames*.5f,float(rig.frames-1)}){
                assert(rig.evaluate(time,palette));
                Transform converted[64];
                assert(cached.evaluate(time,converted));
                assert(!std::memcmp(converted,palette.data(),rig.bones.size()*sizeof(Transform)));
                for(unsigned j=0;j<rig.bones.size();j++)assert(palette[j].point({1,2,3}).finite());
            }
            buf.resize(20);
            assert(!rig.load(buf));
            ++count;
        }
        assert(count && in.eof());
        std::cout<<count<<" clips passed\n";
    }
}
