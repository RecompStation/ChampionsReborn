// ISO-free tests for strip lookup and all-or-nothing replacement.
#include "ps2/rta_terrain.hpp"
#include "ps2/rta_bridge.hpp"
#include "ps2/rta_models.hpp"
#include "ps2/rta_ui.hpp"
#include <cassert>

int main(){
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
    modelInputs.pose[0].first=modelInputs.pose[0].count=0;
    assert(ModelAssets::palette(matrices,modelInputs,0) && matrices[13][12]==100);
    Draw crossing{};
    crossing.projected.slots=1;
    crossing.projected.clip[0][3]=-1;
    assert(!crossing.projectStrip() && crossing.projectStrip(true));
    crossing.projected.clip[0][3]=2;
    crossing.projected.clip[0][2]=0x1p61f;
    assert(crossing.projectStrip(true) && crossing.coords[0][2]==16384);
    // One map cell. The bottom right byte pair carries the atlas address.
    std::vector<std::uint8_t> rows(864);
    rows[434]=3;rows[435]=0x84;
    auto atlas=std::make_shared<ps2::ui::Texture>();
    atlas->width=60;atlas->height=160;
    ps2::ui::Source source;
    source.mapRows(rows,atlas,215,2,0,0,1,0,0,1);
    assert(source.pending.map.empty());
    source.mapRows(rows,atlas,0,2,0,0,1,0,0,1);
    assert(source.pending.map.size()==1);
    auto& quad=source.pending.map.front();
    assert(quad.p[0].u==30.1f && quad.p[0].v==40.1f && quad.p[3].color==0x84808080);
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
    batch.images.push_back({148,148,{}});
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
    batch.images[0]={};
    batch.plan(320,112);
    assert(batch.groups.empty() && batch.triangles.empty());
    batch.images[0]={148,148,{}};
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
    if(ps2::mesh::nativeFrame){
        const auto& clip=model.corners[2].clip;
        assert(clip[0]==1.25f && clip[1]==-2.f && clip[2]==4.f && clip[3]==3.f);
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
