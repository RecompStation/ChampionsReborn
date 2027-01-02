#include "ps2/rta_terrain.hpp"
#include "ps2/rta_models.hpp"
#include <iostream>
#include <cassert>
#include <fstream>
#include <sstream>
#include <bit>

// Stable comparison over decoded values. Never compare struct padding,
// runtime pointers or archive offsets across editions.
static std::uint64_t terrainSignature(const champions::HeightField& field){
    std::uint64_t hash=14695981039346656037ull;
    auto add=[&](std::uint32_t word){
        for(unsigned i=0;i<32;i+=8)hash=(hash^((word>>i)&255))*1099511628211ull;
    };
    auto scalar=[&](float value){add(std::bit_cast<std::uint32_t>(value));};
    add(field.originX);add(field.originY);add(field.columns);add(field.rows);
    scalar(field.samplesPerUnit);scalar(field.inverseCell);scalar(field.maxRadius);
    add(unsigned(field.patches.size()));
    for(auto& p:field.patches){
        add(p.left);add(p.top);add(p.right);add(p.bottom);
        scalar(p.x);scalar(p.y);scalar(p.c);scalar(p.s);
        add(p.z);add(p.mirrored);add(p.u);add(p.v);add(p.width);add(p.height);
        add(p.first);add(p.minimum);
    }
    auto sequence=[&](auto& values){
        add(unsigned(values.size()));
        for(auto v:values)add(v);
    };
    sequence(field.starts);sequence(field.indices);sequence(field.heights);
    return hash;
}

// Compare texture slots and decoded pixels independently of archive layout.
// Stream one image at a time to stay inside the same residency budget.
static std::uint64_t materialSignature(ps2::live::Terrain& t){
    auto bindings=t.bindings();
    std::uint64_t hash=14695981039346656037ull;
    auto add=[&](std::uint32_t value){hash=(hash^value)*1099511628211ull;};
    add(std::uint32_t(bindings.scene));add(std::uint32_t(bindings.scene>>32));
    for(auto& mesh:t.world.meshes)add(mesh.material);
    for(unsigned id=0;id<bindings.materials.size();id++){
        auto& mat=bindings.materials[id];
        add(mat.texture);add(mat.width);add(mat.height);add(mat.cutout);add(mat.combine);add(mat.textureAlpha);
        if(!t.fetch(id) || !bindings.resident(id))throw std::runtime_error("Missing terrain binding");
        for(auto pixel:bindings.image(id).rgba)add(std::bit_cast<std::uint32_t>(pixel));
        t.pixels-=unsigned(t.maps[id].rgba.size());
        t.maps[id]={};t.images[id]={};
        assert(!bindings.resident(id));
    }
    return hash;
}

// Supply a single hub-only replay log, never a mixed-level boot trace.
static void compareHub(const champions::HeightField& field,const char* path){
    std::ifstream input(path);
    unsigned count=0,failures=0;
    for(std::string line;std::getline(input,line);){
        if(line.starts_with("[floor-reference] ")){
            std::istringstream inputRow(line.substr(18));
            unsigned a,b,z,r,h;
            if(!(inputRow>>std::hex>>a>>b>>z>>r>>h))throw std::runtime_error("Malformed floor trace");
            float x=std::bit_cast<float>(a),y=std::bit_cast<float>(b);
            float radius=4*std::sqrt(std::bit_cast<float>(r));
            auto actual=field.floorAt(x,y,std::bit_cast<float>(z),radius);
            if(actual.value_or(-1000000)!=std::bit_cast<int>(h) && ++failures<=5)
                std::cerr<<line<<" actual "<<actual.value_or(-1000000)<<std::endl;
            ++count;
            continue;
        }
        if(!line.starts_with("[height-reference] "))continue;
        std::istringstream record(line.substr(19));
        unsigned a,b,h;
        if(!(record>>std::hex>>a>>b>>h))throw std::runtime_error("Malformed height trace");
        float x=std::bit_cast<float>(a),y=std::bit_cast<float>(b);
        auto actual=field.highest(x,y).value_or(0);
        if(actual!=std::bit_cast<float>(h) && ++failures<=8)
            std::cerr<<x<<" "<<y<<" expected "<<std::bit_cast<float>(h)<<" got "<<actual<<std::endl;
        ++count;
    }
    std::cerr<<"Hub height queries "<<count<<", mismatches "<<failures<<std::endl;
    if(!count || failures)throw std::runtime_error("Height comparison failed");
}

// Exercise lookup independently of which outfits the live route happens
// to wear. This includes repeated first edges and multiple skin palettes.
static void models(ps2::live::Bank& bank){
    using namespace ps2::live;
    ModelAssets assets;
    unsigned sections=0,missing=0,skins=0;
    for(unsigned i=0;i<bank.gear.size();++i){
        auto row=bank.gear[i].data();
        if(load<Key>(row))continue;
        auto base=load<Key>(row+12);
        auto size=load<unsigned>(row+20);
        auto texture=load<Key>(row+24);
        unsigned last=i;
        while(last+1<bank.gear.size() && load<Key>(bank.gear[last+1].data()+12)==base)++last;
        if(load<unsigned>(row+32)>=768 && (last>i || (i && load<Key>(bank.gear[i-1].data()+12)==base))){
            Byte data[256];
            auto sample=[&](Key address){
                bank.disc.clear();
                bank.disc.seekg(address+512);
                assert(bank.disc.read(reinterpret_cast<char*>(data),256));
                unsigned h=2166136261u;
                for(auto v:data)h=(h^v)*16777619u;
                return h;
            };
            auto h=sample(texture);
            auto resolved=assets.archiveMaterial(bank,last,h);
            assert(sample(load<Key>(bank.gear[resolved].data()+24))==h);
            ++skins;
        }
        if(last!=i || size<48)continue;
        Byte header[172];
        bank.disc.clear();bank.disc.seekg(base);
        assert(bank.disc.read(reinterpret_cast<char*>(header),std::min(172u,size)));
        if(header[18]>32 || 44u+4*header[18]>size)continue;
        for(unsigned n=0;n<header[18];++n){
            auto start=load<unsigned>(header+40+4*n),end=load<unsigned>(header+44+4*n);
            if(end>size || start>=end || end-start<64)continue;
            ps2::bridge::Models::Part part{};
            part.bytes=end-start;
            bank.disc.clear();bank.disc.seekg(base+start);
            assert(bank.disc.read(reinterpret_cast<char*>(part.prefix),64));
            if(part.prefix[3]!=4 || part.prefix[7]!=0x69)continue;
            ++sections;
            if(!assets.resolve(bank,part) && ++missing<=6)
                std::cerr<<"missing VIF "<<base<<" section "<<n<<" size "<<part.bytes<<std::endl;
        }
    }
    std::cerr<<sections<<" sections, "<<skins<<" palette bindings, "<<missing<<" missed"<<std::endl;
    assert(sections && skins && !missing);
}

// SELECT uses the style's first mesh for all three tints. The last TEX
// belongs to another VIF with an identical position prefix but different bones.
static void appearanceTints(ps2::live::Bank& bank,char** addresses){
    using namespace ps2::live;
    ModelAssets assets;
    auto read=[&](Key at,auto& bytes){
        bank.disc.clear();
        bank.disc.seekg(at);
        if(!bank.disc.read(reinterpret_cast<char*>(bytes),sizeof bytes))throw std::runtime_error("Hair fixture read failed");
    };
    Key base=std::stoull(addresses[0]);
    Byte header[48],tex[1616];
    read(base,header);
    ps2::bridge::Models::Part part{};
    auto offset=load<unsigned>(header+40);
    part.bytes=load<unsigned>(header+44)-offset;
    Byte mesh[decltype(part)::appearanceBytes];
    assert(part.bytes>=sizeof mesh);
    read(base+offset,mesh);
    std::memcpy(part.prefix,mesh,sizeof part.prefix);
    part.appearanceMesh=champions::content::check(mesh,sizeof mesh);
    for(unsigned i=1;i<=3;i++){
        Key texture=std::stoull(addresses[i]);
        read(texture,tex);
        part.variant=(Key(champions::appearanceSample(tex))<<32)|champions::content::check(header,40);
        auto entry=assets.resolve(bank,part);
        assert(entry && !entry->pieces.empty());
        assert(entry->pieces.front().strip.location==base+offset+8);
        assert(entry->material<bank.gear.size());
        assert(load<Key>(bank.gear[entry->material].data()+24)==texture);
    }
}

int main(int argc,char** argv){
    if(argc<4)return 2;
    ps2::live::Terrain t;
    // A mesh straddling the far plane must keep its texture, even with
    // a reversed camera axis. Only reject fully out-of-range bounds.
    t.depthScale=1000;
    t.depthBias=-9;
    t.view.pose.z={-1,0,0};
    t.view.pose.origin={10,0,0};
    assert(t.inRange({{-120,0,0},{-90,1,1}}));
    assert(!t.inRange({{-120,0,0},{-91,1,1}}));
    t.view={};
    t.depthScale=t.depthBias=0;
    for(unsigned id=0;id<256;id++){
        t.cache[id].rgba.resize(1);
        t.lastUse[id]=++t.clock;t.residentPixels++;t.cutouts.insert(id);
    }
    t.lastUse[0]=++t.clock;
    t.reserveActor(1);
    assert(t.cache.contains(0) && !t.cache.contains(1));
    assert(!t.cutouts.contains(1) && t.residentPixels==255 && t.lastUse.size()==255);
    t.reset(0);
    assert(!t.residentPixels && t.lastUse.empty() && t.cutouts.empty());
    t.files.open(argv[1],argv[2],!ps2::mesh::actorPass);
    int first=3;
    while(argc>=first+5 && std::string_view(argv[first])=="--hair"){
        appearanceTints(t.files,argv+first+1);
        first+=5;
        if(argc==first)return 0;
    }
    if(ps2::mesh::actorPass)models(t.files);
    assert(!t.files.placements.empty());
    for(int k=first;k<argc;k++){
        auto key=std::stoull(argv[k]);
        unsigned i=0;
        for(auto& p:t.files.placements){
            ++i;
            if(t.area(p)!=key)continue;
            auto name=ps2::live::load<std::uint64_t>(p.data()+68);
            auto count=ps2::live::load<unsigned>(p.data()+76);
            auto table=ps2::live::load<unsigned>(p.data()+80);
            assert(t.lookup(name,count,table,argv[1],argv[2])==i);
            assert(!t.lookup(name,count+1,table,argv[1],argv[2]));
            assert(!t.lookup(name,count,table+1,argv[1],argv[2]));
            t.update(i,argv[1],argv[2]);
            if(ps2::mesh::terrainPass=="native-only")assert(t.next==t.end);
            while(t.next<t.end)t.update(i,argv[1],argv[2]);
            if(ps2::mesh::terrainPass=="native-only"){
                if(t.collision.patches.empty()){
                    std::cerr<<"Missing heightfield "<<key<<std::endl;
                    return 1;
                }
                assert(!t.collision.highest(NAN,0));
                assert(!t.collision.highest(1.e9f,1.e9f));
                for(const auto& patch:t.collision.patches)
                    (void)t.collision.highest((patch.left+patch.right)*.5f,(patch.top+patch.bottom)*.5f);
                if(name==0x616e657261726961ull){ // airarena
                    // Same XY, different support based on query elevation.
                    assert(t.collision.support(318,758,65012,6)==-1);
                    assert(t.collision.support(318,758,-36+12,6)==-32);
                    assert(t.collision.support(418,782,65012,6)==-10);
                    assert(t.collision.support(418,782,-45+12,6)==-51);
                }
                if(name==0x627568){
                    if(auto trace=std::getenv("RTA_HUB_HEIGHT_LOG"))compareHub(t.collision,trace);
                    assert(t.collision.highest(59.319f,180.746f)==-35);
                    assert(t.collision.highest(-4.788f,489.999f)==-31);
                }
            }
            assert(t.bindings().scene==name);
            auto signature=materialSignature(t);
            assert(t.sky.valid());
            if(!t.actors.valid())t.readLights(p);
            assert(t.actors.valid());
            for(auto& light:t.fixtures)assert(light.position.finite() && light.radius>0);
            assert(t.level==key && !t.world.vertices.empty());
            t.prepare(t.world.vertices.front().position,nullptr,3);
            assert(t.pixels && t.pixels<=12u*1024*1024);
            t.prepare({1e7f,1e7f,1e7f});
            assert(!t.pixels);
            // Aim a narrow camera at one actual surface. No original packet
            // list, material registers, incoming triangles or live bindings.
            auto& m=t.world.meshes.front();
            auto center=(m.bounds.lo+m.bounds.hi)*.5f;
            t.view={{},6,6};
            t.view.pose.origin=center-champions::Vec{0,0,80};
            t.depthScale=100000;
            t.prepare({1e7f,1e7f,1e7f},&t.view,32768);
            t.plan(640,224);
            assert(!t.groups.empty() && !t.triangles.empty());
            for(auto& g:t.groups){
                assert(g.first+g.count<=t.triangles.size());
                assert(t.images[g.material].w && t.images[g.material].h);
            }
            for(auto& tri:t.triangles)for(auto& corner:tri.p)assert(corner.screen.finite());
            std::cout<<key<<" "<<t.world.indices.size()/3<<" "<<t.missing<<" "<<t.maps.size()<<" "<<terrainSignature(t.collision)<<" "<<signature<<std::endl;
            break;
        }
    }
    for(int i=0;i<30;++i)t.update(0,"","");
    assert(!t.actors.valid() && t.fixtures.empty());
    assert(!t.sky.valid() && !t.level && t.world.vertices.empty() && t.maps.empty());
}
