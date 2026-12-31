// ISO-free tests for strip lookup and all-or-nothing replacement.
#include "ps2/rta_terrain.hpp"
#include "ps2/rta_bridge.hpp"
#include "ps2/rta_models.hpp"
#include "ps2/rta_ui.hpp"
#include <cassert>
#include "ps2/rta_tracks.hpp"
#include "ps2/rta_fifth_hero.hpp"

static void roomAppearance(){
    using namespace ps2::room::five;
    using ps2::live::ModelAssets;
    auto frame=std::make_unique<outfit::Frame>();
    frame->poses=2;frame->parts=2;
    frame->entity[1].gripSlot=3;
    frame->entity[1].socket.joint=12;
    for(unsigned i=0;i<2;++i){
        auto& part=frame->part[i];
        part.pose=i;part.bytes=4096;part.variant=11+i;
        part.prefix[0]=16;part.prefix[8]=37;part.prefix[14]=8;
    }
    std::string hero(0x4c30,0);
    hero[84]=10;
    install(hero);
    auto send=[&](unsigned race){
        outfit::publish(*frame,0,0,race,0,1,0,42);
        std::vector<Snapshot> packets(outfit::outgoing.packets());
        for(auto& packet:packets){
            packet.hp=packet.maxHp=100;
            capture(packet,3);
        }
        return packets;
    };
    auto packets=send(10);
    for(unsigned action=1;action<=3;++action){
        auto tick=packets.front();
        auto animate=[&](unsigned clip){
            tick.equipment[1]=(tick.equipment[1]&65535u)|((160u+clip)<<16);
            receive(tick);
            return outfit::remotePose;
        };
        install(hero);
        assert(animate(action)==160);
        tick.x+=1;
        assert(animate(action)==160+action);
        assert(animate(action)==160+action);
        tick.z+=2;
        assert(animate(action)==160);
        for(unsigned clip=6;clip<=12;++clip)assert(animate(clip)==160+clip);
        tick.y+=1;
        assert(animate(action)==160+action);
        tick.y+=60;
        assert(animate(action)==160);
    }
    install(hero);
    assert(packets.size()>2);
    // A dropped fragment can arrive on the next cycle in arbitrary order.
    for(unsigned i=1;i<packets.size();++i)receive(packets[i]);
    receive(packets.back());
    assert(!outfit::visible.parts);
    receive(packets.front());
    const auto& outfitView=outfit::visible;
    assert(outfitView.parts==2 && outfitView.grips==1 && outfitView.grip[0].asset==12);
    assert(ModelAssets::matchesPrefix(outfitView.part[1],frame->part[1].prefix));
    assert(outfitView.part[1].castSeat==5 && outfitView.part[1].prefix[14]==227);
    frame->part[1].variant=44;
    frame->part[1].prefix[34]=23;
    assert(!ModelAssets::matchesPrefix(outfitView.part[1],frame->part[1].prefix));
    for(auto& packet:send(11))receive(packet);
    assert(outfitView.grip[0].asset==12);
    auto changed=send(10);
    auto corrupt=changed;
    corrupt.front().equipment[2]^=1;
    for(auto& packet:corrupt)receive(packet);
    assert(outfitView.grip[0].asset==12);
    for(auto& packet:changed)receive(packet);
    assert(outfitView.grip[0].asset==44);
    active=true;local=3;scheduledActor=123;
    install(hero,4);
    auto& hand=outfit::resident[0];
    hand.key=123;hand.socket=6;hand.count=1;
    hand.part[0]=frame->part[1];hand.part[0].pose=0;
    auto backup=send(10);
    for(unsigned j=1;j<backup.size();++j)receive(backup[j],4);
    assert(!outfit::shared[4][0].key);
    receive(backup.front(),4);
    auto& restored=outfit::shared[4][0];
    assert(restored.key==123 && restored.socket==6 && restored.count==1);
    assert(ModelAssets::matchesPrefix(restored.part[0],frame->part[1].prefix));
    hand.count=5;
    outfit::Stream invalid;
    assert(!outfit::transferHands(invalid,false,outfit::resident));
    active=false;local=scheduledActor=0;
    install({});
    assert(!outfitView.parts && !restored.key);
}

static void retargetAdapter(){
    using namespace ps2::sandbox_motion;
    std::vector<std::uint8_t> ram(0x100000);
    constexpr unsigned bank=0x80000,weapon=bank+0x1e000;
    auto put=[&](unsigned pos,unsigned v){std::memcpy(ram.data()+pos,&v,4);};
    put(bank,0x53424d31);
    put(bank+4,1+11*8+3);
    char bytes[160]{};
    const Clip gear{11,4,weapon-bank,sizeof bytes,"idle",bytes};
    const Clip skill{11,3,16,sizeof bytes,"cast",bytes};
    stances={&gear,1};
    skills={&skill,1};
    pages[0]={bytes,sizeof bytes};
    for(unsigned i:{8u,12u,16u}){
        unsigned offset=96+i;
        std::memcpy(bytes+i,&offset,4);
        put(weapon+i,trackBase+offset);
        put(bank+16+i,bank+16+offset);
    }
    auto test=[&](unsigned addr){return nativeClip(ram,0,11,3,addr).size();};
    assert(test(weapon)==sizeof bytes && test(bank+16)==sizeof bytes);
    using ps2::room::five::MotionBank;
    using ps2::room::five::BorrowMotion;
    using ps2::room::five::parkedMotion;
    constexpr unsigned fourth=MotionBank::base;
    std::memcpy(ram.data()+fourth,ram.data()+bank,MotionBank::size);
    for(unsigned seat=4;seat<8;++seat){
        BorrowMotion borrow(ram.data(),seat);
        assert(!ram[fourth+4]);
        put(fourth+4,seat);
    }
    for(unsigned seat=4;seat<8;++seat){
        BorrowMotion borrow(ram.data(),seat);
        assert(ram[fourth+4]==seat);
        assert(nativeClip(ram,3,11,3,fourth+gear.offset,parkedMotion[seat-4].bytes).size()==sizeof bytes);
    }
    assert(nativeClip(ram,3,11,3,fourth+gear.offset).size()==sizeof bytes);
    put(fourth,123);
    {BorrowMotion borrow(ram.data(),4);assert(ram[fourth]==123);}
    assert(ram[fourth]==123);
    assert(!test(weapon+4) && !test(0xfffffffcu));
    assert(nativeClip(ram,1,11,3,weapon).empty());
    assert(nativeClip(ram,0,11,2,weapon).empty());
    assert(nativeClip(ram,0,2,3,weapon).empty());
    put(weapon+24,42); // Game-owned event data may change.
    assert(test(weapon)==sizeof bytes);
    put(weapon+8,trackBase+pageSize+104);
    assert(!test(weapon));
    put(weapon+8,trackBase+104);
    pages[0].size=112;
    assert(!test(weapon));
    put(bank+16+116,42);
    assert(!test(bank+16));
    skills={};stances={};pages[0]={};

    unsigned grips[2][4][13]{};
    for(auto& group:grips)for(auto& grip:group){
        grip[0]=12;
        grip[1]=grip[5]=grip[9]=0x3f800000;
    }
    templates=grips;
    std::uint8_t sockets[7*52]{61};
    sockets[52]=42;
    float local[12]{},shift=3;
    std::memcpy(sockets+52+40,&shift,4);
    unsigned joint=0;
    assert(!missingGrip(sockets,5,11,42,joint,local));
    assert(missingGrip(sockets,5,11,64,joint,local));
    assert(joint==42 && local[0]==1 && local[9]==shift);
    assert(missingGrip(sockets,3,6,64,joint,local) && joint==61);
    assert(missingGrip(sockets,4,7,64,joint,local) && joint==12);
    assert(missingGrip(sockets,6,4,64,joint,local) && joint==61);
    assert(!missingGrip(sockets,6,12,64,joint,local));
    assert(!missingGrip(Bytes{sockets,363},6,4,64,joint,local));
    sockets[363]=1;
    assert(!missingGrip(sockets,6,4,64,joint,local));
    templates=nullptr;
}


static void actorSubmission(){
    using namespace ps2::live;
    ModelAssets assets;
    auto inputs=std::make_unique<ps2::bridge::Models>();
    auto& m=*inputs;
    m.poses=2;m.parts=1;m.joints=1;
    m.pose[0].count=1;
    m.entity[0].kind=champions::EntityKind::player;
    m.identity[0]=91;
    m.liveIdentities={91};
    auto& grip=m.entity[1];
    grip.kind=champions::EntityKind::equipment;
    grip.parent=0;grip.gripSlot=3;grip.gripAsset=88;grip.socket.joint=0;
    m.link();
    auto& part=m.part[0];
    part.pose=1;part.variant=88;
    auto cold=assets.prepare(m,1);
    assert(!cold.snapshot);
    if(ps2::mesh::terrainPass!="native-only"){
        assert(assets.handles.empty());
        return;
    }
    auto h=assets.handles.at(91);
    auto child=assets.graph.child(h,3);
    assert(assets.graph.parent(child)==h);
    auto& entry=assets.entries[ModelAssets::partKey(part)];
    entry.key=part;
    auto mesh=std::make_shared<champions::display::Geometry>();
    mesh->points.resize(3);mesh->texels.resize(3);mesh->indices={0,1,2};
    for(auto& v:mesh->points)v.weights=255;
    assert(mesh->seal([](auto&,auto&){}));
    auto& piece=entry.pieces.emplace_back();
    piece.mesh=mesh;piece.source=7;
    assert(!assets.prepare(m,2).snapshot); // Unconfirmed disc pair.
    entry.exactEquipment=true;
    auto frame=assets.prepare(m,3).snapshot;
    assert(frame && frame->draws.size()==1 && frame->draws[0].entity==child);
    assert(frame->draws[0].parent==h && frame->draws[0].pose);
    m.parts=m.poses=0;
    assets.prepare(m,4);
    assert(assets.graph.child(h,3)==child);
    m.parts=1;m.poses=2;
    grip.gripAsset=89;
    assert(!assets.prepare(m,5).snapshot); // Old part must not follow the replacement.
    auto changed=assets.graph.child(h,3);
    assert(!assets.graph.valid(child) && changed.generation!=child.generation);
    m.identity[0]=92;m.liveIdentities={92};m.link();
    assets.prepare(m,6);
    assert(!assets.graph.valid(h) && !assets.graph.valid(changed));
    assert(assets.graph.valid(assets.handles.at(92)) && assets.handles.size()==1);
    assert(frame->draws[0].entity==child && frame->draws[0].pose->count==64);
    m.poses=1;m.pose[0].count=0;part.pose=0;
    m.sceneryCamera=engine::render::identity;
    m.entity[0].kind=champions::EntityKind::projectile;
    m.entity[0].placed=true;
    m.entity[0].placement=engine::render::identity;
    m.sceneryCamera[12]=100;
    m.pose[0].base[12]=5;
    m.identity[0]=93;m.liveIdentities={93};
    piece.source=champions::none;
    assert(!assets.prepare(m,7).snapshot);
    auto shot=assets.handles.at(93);
    piece.source=7;
    auto warm=assets.prepare(m,8).snapshot;
    assert(warm && warm->draws.front().entity==shot);
    assert(warm->draws.front().clip[12]==5);
    m.entity[0].kind=champions::EntityKind::destructible;
    m.identity[0]=94;m.liveIdentities={94};
    auto debris=assets.prepare(m,9).snapshot;
    assert(debris && !assets.graph.valid(shot) && debris->draws.front().entity!=shot);
    ++part.variant;
    assert(!assets.prepare(m,10).snapshot);
    assert(warm->draws.front().mesh==mesh && warm->draws.front().material==7);
    champions::PoolOccupancy mask;
    auto next=[](unsigned p){return p==104?112u:0u;};
    assert(mask.read(100,4,104,next) && mask.limit==512);
    assert(!mask.vacant[0] && mask.vacant[1] && !mask.vacant[2] && mask.vacant[3]);
    assert(!mask.read(100,4,104,[](unsigned p){return p;}));
    assert(!mask.read(100,4,101,next) && !mask.read(100,4,2148,next));
}

// Compare ordered strip casting with the scalar triangle path across
// worker grains, scratch reuse, invalid clips and an exhausted budget.
static void orderedCasters(){
    using namespace champions;
    using Batch=ps2::live::ActorBatch;
    std::vector<Batch> strips(1100);
    Scene scene;
    scene.camera.fx=scene.camera.fy=1;
    lighting::Frame frame;
    display::Interface ui;
    display::Effects fx{false,true,false,false};
    std::array<engine::render::Pixel,2> pixels{{{210,45,11,128},{20,32,80,0}}};
    render::Image image{2,1,pixels};
    for(unsigned pass=0;pass<3;++pass){
        frame.build(scene,100,0,{0,0,1},true,pass==1);
        if(pass==2)frame.map.budget=100;
        auto expected=frame.map;
        unsigned count=0,lookups=0;
        for(unsigned k=0;k<strips.size();++k){
            auto& b=strips[k];
            b.material=k;b.count=4;b.sky=k%29==0;
            Vec pos[4];Vertex tex[4]{};
            bool valid[4];
            for(unsigned j=0;j<4;j++){
                auto& v=b.corners[j];
                v.clip[0]=float(k%13)+float(j%2)-6;
                v.clip[1]=float(k%17)+float(j/2)-8;
                v.clip[2]=12+float((k+pass)%7);
                v.clip[3]=(j==0 && k%9==pass)?0.f:1.f;
                v.u=(j%2)*24;
                tex[j].u=v.texU(2);
                v.restart=j==3 && k%11==pass;
                valid[j]=frame.fromClip(v.clip,1,1,pos[j]);
            }
            if(b.sky || !expected.budget)continue;
            ++lookups;
            for(unsigned j=2;j<4;j++){
                if(b.corners[j].restart || !valid[j] || !valid[j-1] || !valid[j-2])continue;
                expected.cast(pos[j-2],pos[j-1],pos[j],{},image,&tex[j-2],&tex[j-1],&tex[j],true);
                ++count;
            }
        }
        unsigned issued=0;
        auto casts=fx.illuminate(frame,1,1,1,ui,{},{},std::span<const Batch>(strips),[&](Id id){
            assert(id%29!=0);
            ++issued;
            return display::Surface{image,true};
        });
        assert(issued==lookups && casts==count && frame.map.budget==expected.budget);
        auto equal=[](const auto& a,const auto& b){
            return a.size()==b.size() && (a.empty() || !std::memcmp(a.data(),b.data(),a.size()*sizeof(a[0])));
        };
        assert(equal(frame.map.samples,expected.samples) && equal(frame.map.lower,expected.lower));
    }
}

int main(){
    roomAppearance();
    orderedCasters();
    actorSubmission();
    retargetAdapter();
    using namespace ps2::live;
    // CPU camera, packed joint transform and homogeneous clipping.
    float camera[16]={800,0,0,0, 0,400,0,0, 0,0,-2,1, 0,0,1024,0};
    auto lens=ps2::bridge::sceneLens(camera);
    assert(lens.x==800 && lens.y==400 && lens.bias==-32 && lens.scale==16384);
    camera[2]=std::numeric_limits<float>::infinity();
    assert(!ps2::bridge::sceneLens(camera).scale);
    ps2::bridge::Models::Pose root{};
    float unit[16]={1,0,0,0,0,1,0,0,0,0,1,0,10,20,30,1};
    float local[12]={0,1,0,-1,0,0,0,0,1,3,4,5};
    ps2::bridge::Models::project(root,local,unit);
    assert(root.base[1]==1 && root.base[4]==-1 && root.base[12]==13 && root.base[14]==35);
    ActorBatch edge{};
    edge.count=3;
    for(auto& corner:edge.corners){corner.clip[0]=641;corner.clip[3]=1;}
    assert(!edge.visible(640,224));
    edge.corners[2].clip[0]=-650;
    assert(edge.visible(640,224));
    for(auto& corner:edge.corners)corner.clip[3]=-1;
    assert(!edge.visible(640,224));
    std::array<champions::render::Pixel,2> pixels={{{1,2,3,0},{4,5,6,0}}};
    assert(!Terrain::masked({2,1,pixels}));
    pixels[1][3]=128;
    assert(Terrain::masked({2,1,pixels}));
    std::array<champions::render::Pixel,64> gloss{};
    for(unsigned i=1;i<64;i++)gloss[i][3]=i;
    gloss.back()[3]=128;
    assert(!Terrain::masked({8,8,gloss}));
    champions::animation::Rig::Local firstPose{},secondPose{};
    firstPose.q[0]=1;secondPose.q[0]=-1;secondPose.t[1]=8;
    champions::animation::Rig::mix(firstPose,secondPose,.25f);
    assert(firstPose.q[0]==1 && firstPose.t[1]==2);
    ps2::ui::List packet;
    auto& modelInputs=packet.models;
    modelInputs.poses=modelInputs.joints=modelInputs.pose[0].count=1;
    for(unsigned i=0;i<4;i++)modelInputs.pose[0].base[5*i]=1;
    modelInputs.pose[0].base[12]=100;
    modelInputs.joint[0].m[0]=4096;
    modelInputs.joint[0].m[3]=-96;
    float matrices[64][16]{};
    assert(ModelAssets::palette(matrices,modelInputs,0));
    assert(matrices[0][0]==1 && matrices[0][12]==98.5f);
    modelInputs.pose[0].first=1024;
    assert(!ModelAssets::palette(matrices,modelInputs,0));
    // Full scenery budget with all five selection rigs still on screen.
    modelInputs.joints=modelInputs.worldJoints;
    assert(!modelInputs.fits(1) && modelInputs.fits(64,true));
    for(unsigned n=0;n<modelInputs.previewSlots;++n){
        assert(modelInputs.fits(64,true));
        modelInputs.pose[0].first=modelInputs.joints;
        modelInputs.pose[0].count=64;
        modelInputs.joints+=64;
        modelInputs.previewJoints+=64;
        assert(ModelAssets::palette(matrices,modelInputs,0));
    }
    assert(!modelInputs.fits(1,true) && !modelInputs.fits(1));
    ++modelInputs.pose[0].first;
    assert(!ModelAssets::palette(matrices,modelInputs,0));
    modelInputs.joints=1;modelInputs.previewJoints=0;
    modelInputs.pose[0].first=modelInputs.pose[0].count=0;
    assert(ModelAssets::palette(matrices,modelInputs,0) && matrices[13][12]==100);
    Draw crossing{};
    crossing.projected.slots=1;
    crossing.projected.clip[0][3]=-1;
    assert(!crossing.projectStrip() && crossing.projectStrip(true));
    crossing.projected.clip[0][3]=2;
    crossing.projected.clip[0][2]=0x1p61f;
    assert(crossing.projectStrip(true) && crossing.coords[0][2]==16384);
    crossing.coords[0][0]=123;
    assert(crossing.projectStrip(true,true) && crossing.coords[0][2]==16384 && crossing.coords[0][0]==123);
    crossing.projected.clip[0][0]=INFINITY;
    assert(!crossing.projectStrip(true,true));
    // One map cell. The bottom right byte pair carries the atlas address.
    std::vector<std::uint8_t> rows(864);
    rows[434]=3;rows[435]=0x84;
    auto atlas=std::make_shared<ps2::ui::Texture>();
    atlas->width=60;atlas->height=160;
    ps2::ui::Source source;
    {
        // Adjacent WORLD cells share their last/first row on X and
        // last/first column on Y, including the guard sample for UVs.
        ps2::ui::Source pool;
        auto add=[&](unsigned x,unsigned y){
            std::array<std::uint8_t,2560> rows{};
            for(unsigned i=0;i<32;++i)for(unsigned j=0;j<32;++j){
                auto h=3*(x+i)+2*(y+j);
                rows[80*i+16+2*j]=h&255;
                rows[80*i+17+2*j]=h>>8;
            }
            float m[16]={0,0,0x1p54f,0,1,0,0,0,0,1,0,0,float(x*4),float(y*4),0x1p54f,1};
            pool.surface(rows,m,0x40808080,atlas);
        };
        add(0,0);add(30,0);add(0,30);
        auto& cells=pool.pending.water;
        assert(cells.size()==2700);
        auto match=[](const auto& a,const auto& b){
            assert(a.x==b.x && a.y==b.y && a.z==b.z && a.u==b.u && a.v==b.v);
        };
        for(unsigned i=0;i<30;++i)for(unsigned j=0;j<2;++j){
            match(cells[30*i+29].p[2+j],cells[900+30*i].p[j]);
            match(cells[870+i].p[2*j],cells[1800+i].p[2*j+1]);
        }
    }
    {
        std::vector<std::uint8_t> payload(32768);
        auto verify=[&](unsigned dims){
            std::uint64_t expected=dims;
            for(auto b:payload)expected=(expected^b)*1099511628211ull;
            assert(source.payloadKey(payload,dims)==expected);
        };
        for(unsigned i=0;i<8;++i){
            payload.back()=i;
            verify(128u<<16|256);
            verify(128u<<16|256);
            verify(256u<<16|128);
        }
        payload.back()=0;
        verify(128u<<16|256);
        payload.resize(65537);
        verify(128u<<16|256);
    }
    {
        // An undiscovered tile has four clear corners. Any one corner
        // must still reveal the tile, including at the right grid edge.
        ps2::ui::Source strip;
        std::vector<std::uint8_t> grid(864);
        strip.mapRows(grid,atlas,214,2,0,0,1,0,0,1);
        assert(strip.pending.map.empty());
        for(unsigned k=0;k<4;k++){
            auto& alpha=grid[429+2*(k&1)+432*(k>>1)];
            alpha=128;
            strip.mapRows(grid,atlas,214,2,0,0,1,0,0,1);
            assert(strip.pending.map.size()==k+1);
            assert(strip.pending.map.back().p[k].color==0x80808080u);
            alpha=0;
        }
        strip.pending.map.resize(8191);
        grid[3]=128;
        strip.mapRows(grid,atlas,0,3,0,0,1,0,0,1);
        assert(strip.pending.map.size()==8192);
    }
    source.mapRows(rows,atlas,215,2,0,0,1,0,0,1);
    assert(source.pending.map.empty());
    source.mapRows(rows,atlas,0,2,0,0,1,0,0,1);
    assert(source.pending.map.size()==1);
    auto& quad=source.pending.map.front();
    assert(quad.p[0].u==30.5f && quad.p[0].v==40.5f && quad.p[3].color==0x84808080);
    // Inverse of the eight atlas orientations used by the game.
    constexpr unsigned order[8][4]={{0,1,2,3},{2,3,0,1},{1,0,3,2},{3,2,1,0},
                                    {0,2,1,3},{2,0,3,1},{1,3,0,2},{3,1,2,0}};
    for(unsigned rotation=0;rotation<8;++rotation){
        rows[434]=3|(rotation<<5);
        source.pending.map.clear();
        source.mapRows(rows,atlas,0,2,0,0,1,0,0,1);
        assert(source.pending.map.size()==1);
        for(unsigned corner=0;corner<4;++corner){
            unsigned slot=order[rotation][corner];
            auto p=source.pending.map.front().p[(slot>>1)|((slot&1)<<1)];
            assert((p.u>35)==bool(corner&2) && (p.v>45)==bool(corner&1));
        }
    }
    for(float d:{.7f,.1f,.5f}){
        ps2::ui::LayerQuad cell{};
        cell.depth=d;
        source.pending.water.push_back(cell);
    }
    auto sorted=ps2::ui::exchange.take(ps2::ui::exchange.publish(source.pending));
    assert(sorted.water.size()==3 && sorted.water[0].depth==.1f && sorted.water[2].depth==.7f);
    {
        using Material=engine::render::gpu::Surface;
        auto rgb=std::make_shared<ps2::ui::Texture>();
        rgb->width=rgb->height=1;
        rgb->rgba.push_back({40,50,60,0});
        auto mask=std::make_shared<ps2::ui::Texture>(*rgb);
        mask->rgba[0][3]=127;
        champions::display::Interface list;
        ps2::ui::LayerQuad patch{};
        patch.depth=.5f;patch.image=rgb;
        list.water.push_back(patch);
        list.effects.push_back(patch);
        patch.image=mask;
        list.water.push_back(patch);
        champions::display::Frame frame;
        frame.w=320;frame.h=224;
        frame.appendInterface(list);
        assert(frame.vertices.size()==18);
        auto bits=Material::ripple|Material::vertexOpacity;
        assert((frame.vertices[0].texture&bits)==bits);
        assert((frame.vertices[6].texture&bits)==Material::ripple);
        assert(!(frame.vertices[12].texture&bits));
    }
    source.pending.map=std::move(sorted.map);
    std::array<std::uint8_t,32> upload{};
    upload[0]=1;upload[7]=0x08;
    auto key=source.imageKey(upload,0x10001);
    assert(key && source.imageKey({},0x10001)==0);
    upload[20]=1;
    assert(key!=source.imageKey(upload,0x10001));
    std::array<std::uint8_t,64> padded{};
    std::copy(upload.begin(),upload.end(),padded.begin());
    padded[32]=1;padded[56]=0x62;
    assert(source.payload(padded).size()==32);
    source.loadArt(upload);
    assert(source.art.empty());
    auto id=ps2::ui::exchange.publish(source.pending);
    assert(ps2::ui::exchange.take(id).map.size()==1 && ps2::ui::exchange.take(id).map.empty());
    // A level may supply only its rotated and translated terrain matrix.
    float placed[4][4]={{0,2000,0,0},{-4000,0,0,0},{0,0,-4*0x1p46f,4},{0,0,900*0x1p46f,100}};
    ps2::bridge::Input frame{};
    ps2::bridge::calibrate(placed,true);
    ps2::bridge::finish(frame);
    assert(frame.lens.scale==1000 && frame.lens.bias==-1 && frame.lens.x==1000 && frame.lens.y==500);
    placed[2][3]=0;
    ps2::bridge::calibrate(placed,true);
    ps2::bridge::finish(frame);
    assert(!frame.lens.scale);

    // No input triangles or GS buffers. Use a packed texture on a larger page.
    Terrain batch;
    batch.strips[123]=0;
    batch.world.vertices={{{0,0,10},.5f,0,{}},{{1,0,10}},{{0,1,10}},{{1,1,10}}};
    batch.world.indices={0,1,2,1,2,3};
    batch.world.meshes.push_back({0,6,0,{{0,0,10},{1,1,10}}});
    std::vector<champions::render::Pixel> terrainPixels(148*148);
    batch.images.push_back({148,148,terrainPixels});
    auto project=[&]{
        return batch.projectStrip(123,{{},1,1},1000,-1,320,112.5f,{0,1024,1024});
    };
    assert(project() && batch.staged.size()==2);
    auto corner=batch.staged[0].p[0];
    assert(corner.screen.x==320 && corner.screen.y==112.5f && corner.screen.z==99);
    assert(corner.u==74.f/1024);
    // The independent pass has no original draw list, strip offsets,
    // texture page sizes or material state. Test clipping and residency.
    batch.strips.clear();
    batch.world.materials.push_back({0,148,148});
    batch.view={{},1,1};batch.depthScale=1000;batch.depthBias=-1;
    batch.plan(320,112);
    assert(batch.groups.size()==1 && batch.triangles.size()==2);
    assert(batch.triangles.front().p[0].u==.5f);
    assert(batch.triangles.front().p[0].screen.z==99);
    // Two unrelated vertices with the same scratch slot must retain
    // distinct attributes. A later camera must reproject both of them.
    auto last=batch.world.vertices.back();
    last.u=.75f;
    batch.world.vertices.resize(129);
    batch.world.vertices[128]=last;
    batch.world.indices.back()=128;
    batch.view.pose.origin.z=5;
    batch.plan(320,112);
    assert(batch.triangles.size()==2);
    assert(batch.triangles.front().p[0].u==.5f && batch.triangles.back().p[2].u==.75f);
    assert(batch.triangles.front().p[0].screen.z==199);
    batch.view.pose.origin.z=0;
    batch.world.vertices.resize(4);
    batch.world.indices.back()=3;
    batch.images[0]={};
    batch.plan(320,112);
    assert(batch.groups.empty() && batch.triangles.empty());
    batch.images[0]={148,148,terrainPixels};
    batch.view.pose.origin.x=100;
    batch.plan(320,112);
    assert(batch.triangles.empty());
    batch.view.pose.origin.x=0;
    batch.strips[123]=0;
    batch.world.vertices.back().position.z=-1;
    batch.plan(320,112);
    assert(batch.triangles.size()==3);
    for(auto& triangle:batch.triangles)for(auto& p:triangle.p)
        assert(p.screen.finite() && p.screen.z>=1 && p.screen.z<=65535);
    assert(!project()); // even a failure on the last triangle keeps the original
    batch.reset(0);
    assert(!project() && batch.staged.empty());
    Terrain terrainTest;
    terrainTest.files.gear.resize(1);
    terrainTest.pieces[0].keys={123};
    frame.wornCount=1;
    terrainTest.equipment(&frame);
    assert(terrainTest.owner(123)==4);
    terrainTest.pieces[0].coordinates[123]={{0,1},{2,3},{4,5},{6,7}};
    assert(!terrainTest.wornUV(4,123,2) && !terrainTest.wornUV(4,123,5));
    assert(terrainTest.wornUV(4,123,4)[2][1]==7);
    assert(!terrainTest.wornUV(4,124,4) && !terrainTest.wornUV(0,123,4));
    frame.wornCount=2;
    frame.worn[1].slot=1;
    terrainTest.equipment(&frame);
    assert(!terrainTest.owner(123));
    terrainTest.equipment(static_cast<const ps2::bridge::Input*>(nullptr));
    assert(terrainTest.pieces.empty());

    Byte bytes[128]{};
    bytes[0]=1;
    bytes[6]=2;
    bytes[22]=3;
    bytes[23]=106;
    bytes[24]=255;
    bytes[38]=5;
    bytes[39]=105;
    bytes[72]=11;
    bytes[73]=192;
    bytes[74]=1;
    bytes[75]=108;
    bytes[76]=3;
    bytes[92]=0x46;
    bytes[95]=20;
    bytes[99]=1;
    bytes[102]=3;
    bytes[103]=101;
    Strip strip{};
    assert(!strip.unpack(bytes,69,3));
    assert(strip.unpack(bytes,sizeof bytes,3));
    assert(strip.program==0x230 && strip.data[11][0]==3);
    Byte pickup[sizeof bytes+16]{};
    std::memcpy(pickup,bytes,92);
    std::memcpy(pickup+108,bytes+92,sizeof bytes-92);
    pickup[92]=12;pickup[93]=128;pickup[94]=3;pickup[95]=106;
    pickup[108]=0x44;
    Strip specular{};
    assert(specular.unpack(pickup,sizeof pickup,3) && specular.program==0x220);
    assert(!specular.unpack(pickup,107,3));
    pickup[94]=4;
    assert(!specular.unpack(pickup,sizeof pickup,3));
    auto input=strip;
    for(int i=0;i<3;++i)input.data[i][0]+=500;
    auto data=reinterpret_cast<const Byte*>(input.data);
    assert(strip.matches(data,3,true));
    assert(!strip.matches(data,3,false));
    input.data[4][0]++;
    assert(!strip.matches(data,3,true));
    input.data[4][0]--;
    input.data[10][2]++;
    assert(!strip.matches(data,3,true));

    // No original packet or material registers. Recover topology, seam
    // restarts and model ownership entirely from an ISO strip and pose.
    Bank files;
    files.gear.resize(1);
    files.gear[0][20]=64;
    Strip body{};
    body.location=24;body.slots=4;body.seams=12;
    body.data[8]={32769,1,10,0};
    body.data[9]={32772,1,1,0};
    body.data[10]={7,1,1,0};
    body.uv[2][1]=62;
    Draw pose{};
    pose.kind=1;pose.stride=3;pose.coords[2][2]=500;
    pose.projected.clip[2]={1.25f,-2.f,0x1p44f,3.f};
    ActorBatch model;
    assert(model.assemble(body,pose,3,files));
    {
        // Relocation must not change the native mesh ID or sampling coordinates.
        champions::display::Geometry a,b,c;
        for(auto* g:{&a,&b,&c}){g->points.resize(4);g->indices={0,1,2,2,1,3};}
        assert(ModelAssets::finishMesh(a,body));
        auto relocated=body;relocated.location+=4096;
        assert(ModelAssets::finishMesh(b,relocated) && a.identity==b.identity);
        assert(a.texels[2].v/128==model.corners[2].texV(128));
        relocated.uv[2][1]++;
        assert(ModelAssets::finishMesh(c,relocated) && c.identity!=a.identity);
        ActorBatch cached;
        assert(cached.assemble(body,pose,3,files,&a,model.material));
        assert(!cached.assemble(body,pose,3,files,&a,1));
    }
    if(ps2::mesh::nativeFrame){
        const auto& clip=model.corners[2].clip;
        // Clip depth is in units of 2^46, before perspective division.
        assert(clip[0]==1.25f && clip[1]==-2.f && clip[2]==.25f && clip[3]==3.f);
        pose.projected.clip[2][2]=0x1p48f;
        assert(model.assemble(body,pose,3,files) && clip[2]==4.f);
        pose.projected.clip[2][2]=0x1p44f;
        pose.projected.clip[2][0]=std::numeric_limits<float>::infinity();
        assert(!model.assemble(body,pose,3,files));
        pose.projected.clip[2][0]=1.25f;
        assert(model.assemble(body,pose,3,files));
    }
    assert(model.corners[0].restart && !model.corners[2].restart);
    assert(model.corners[2].v==62 && model.corners[2].z==500);
    assert(!model.corners[3].restart);
    ps2::bridge::Builder graph;
    graph.begin(12,true);
    graph.appendActor(model,320,112,7,64,64);
    assert(graph.scene->indices.size()==6 && graph.scene->vertices.size()==4);
    frame.view=true;
    frame.lens={320,112,1000,-1};
    frame.count=3;
    frame.actors[0]={{0,0,0},0,11,70};
    frame.actors[1]={{4,5,6},259,0,71};
    frame.actors[2]={{7,8,9},260,606,0x100000001ull};
    assert(graph.complete(frame));
    auto& nodes=graph.scene->nodes;
    assert(nodes[1].kind==champions::Kind::player && nodes[1].identity==70);
    assert(nodes[2].kind==champions::Kind::enemy && nodes[2].slot==255);
    assert(nodes[3].kind==champions::Kind::pickup && nodes[3].slot==0);
    assert(nodes[3].identity==0x100000001ull && nodes[3].model==606);
    graph.begin(13,true);
    frame.count=0;
    graph.appendActor(model,320,112,7,64,64);
    assert(graph.complete(frame) && graph.scene->nodes.size()==2);
    body.data[8][2]=400;
    assert(!model.assemble(body,pose,3,files));
    body.data[8][2]=10;body.location=64;
    assert(!model.assemble(body,pose,3,files));
    Draw draw;
    draw.kind=3;
    draw.stride=3;
    draw.projected.slots=3;
    Quad original[10]{{0x8003,0x308e4000,0x413,0}};
    Byte output[sizeof original];
    auto src=reinterpret_cast<const Byte*>(original);
    for(unsigned i=0;i<3;++i){
        draw.projected.clip[i]={float(i),-1.f,0x1p44f,1.f};
        original[3+i*3]={32768+16*i,32752,0x60000004,0x8000};
    }
    assert(draw.projectStrip() && !draw.independent);
    assert(draw.validate(src,10));
    auto reference=original[3];
    original[3]={0,0,0x60000000,0x8000};
    original[1][0]=42;
    draw.emit(src,output);
    assert(read(output,3)==reference && read(output,1)[0]==0);
    original[3]=reference;
    assert(!draw.validate(src,10));
    original[1][0]=0;
    assert(!std::memcmp(output,src,sizeof output));
    original[9][2]++;
    assert(!draw.validate(src,10));
    original[9][2]--;
    assert(!draw.validate(src,9));
    draw.projected.clip[0][3]=0;
    assert(!draw.projectStrip());
    draw.instance=1;
    for(unsigned i=0;i<3;++i)draw.projected.clip[i]={float(i)+.03125f,-.96875f,4.5f*0x1p42f,1.f};
    assert(draw.projectStrip() && draw.independent);
    original[3]={0,0,0x60000000,0x8000};
    assert(draw.validate(src,10));
    draw.emit(src,output);
    assert(read(output,3)==reference);
}
