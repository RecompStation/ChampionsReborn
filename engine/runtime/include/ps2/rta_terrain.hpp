#pragma once
#include "champions/frame.hpp"
#include "ps2/rta_campaign.hpp"
#include "ps2/rta_con_music.hpp"
#include "ps2/rta_fifth.hpp"
#include "champions/heightfield.hpp"
#include "champions/entities.hpp"
#include "ps2/rta_live.hpp"
#include "champions/lighting.hpp"
#include <bit>
#include <string_view>

namespace ps2::live {
// A placement is the level instance, not the source mesh. Multiple instances
// may share the same strip extent while using different rotations or skins.
struct Terrain : champions::display::MaterialLibrary {
    using Id=champions::Id;
    using Vec=champions::Vec;
    champions::HeightField collision;
    champions::TerrainLights localLights{};
    // Original terrain modulation is neutral at 128. Apply the authored
    // falloff before clipping, independently of optional shader lighting.
    auto terrainColor(const champions::Vertex& vertex)const{
        auto color=vertex.color;
        for(unsigned i=0;i<localLights.count;++i){
            auto& light=localLights.sources[i];
            Vec d=vertex.position-light.position;
            float weight=1.f-d.dot(d)*light.inverseRadiusSquared;
            if(!(weight>0))continue;
            auto add=[&](unsigned k,float c){color[k]=std::uint8_t(std::min(255.f,color[k]+weight*c));};
            add(0,light.rgb.x);add(1,light.rgb.y);add(2,light.rgb.z);
        }
        return color;
    }
    bool importCollision(std::span<const Byte> bytes){
        // Both the disc and the CON archive paths need the same spawn grid.
        bool ok=collision.importWorld(bytes);
        fifth::terrain(collision);
        return ok;
    }
    void readCollision(const Bank::Placement& place){
        auto start=area(place);
        unsigned bytes=load<Id>(place.data()+80);
        if(!start || start>=(Key(1)<<35) || bytes<132 || bytes>(8u<<20))return;
        std::vector<Byte> buffer(bytes);
        files.disc.clear();
        if(!files.disc.seekg(start) || !files.disc.read(reinterpret_cast<char*>(buffer.data()),bytes))return;
        bool ok=importCollision(buffer);
        if(os::env("RTA_ENGINE_STATS")=="1")
            std::fprintf(stderr,"[heightfield] loaded=%u patches=%zu cells=%zu\n",unsigned(ok),
                collision.patches.size(),collision.starts.empty()?0:collision.starts.size()-1);
    }
    champions::lighting::Environment sky{},actors{};
    std::vector<champions::lighting::Light> fixtures;
    std::array<champions::lighting::Flame,512> flames{};
    // OBJECTS.OB uses a variable record length and a separate string pool.
    // Colours for flames are renderer defaults. Locations come from the ISO.
    unsigned backdrop{};
    void readLights(const Bank::Placement& place){
        auto offset=load<Key>(place.data()+120);
        auto size=load<Id>(place.data()+128);
        if(size<8 || size>(4u<<20) || offset>=(Key(1)<<35))return;
        files.disc.clear();
        packet.resize(size);
        if(!files.disc.seekg(offset) || !files.disc.read(reinterpret_cast<char*>(packet.data()),size))return;
        importLights(packet);
    }
    void importLights(std::span<const Byte> bytesIn){
        if(bytesIn.size()<8)return;
        auto data=bytesIn.data();
        auto size=bytesIn.size();
        auto count=load<Id>(data),pool=load<Id>(data+4);
        if(pool<8 || pool>size || count>(pool-8)/24)return;
        const bool auditSupport=donorTerrain && os::env("RTA_ENGINE_STATS")=="1";
        unsigned checked=0,unsupported=0;
        unsigned at=8;
        for(unsigned i=0;i<count;i++){
            if(at>pool-24)return;
            auto p=data+at;
            unsigned id=load<Id>(p),bytes=load<std::uint16_t>(p+4);
            if(bytes<24 || bytes>pool-at || id>=size-pool)return;
            at+=bytes;
            auto text=reinterpret_cast<const char*>(data+pool+id);
            auto end=static_cast<const char*>(std::memchr(text,0,std::min<std::size_t>(80,size-pool-id)));
            if(!end)continue;
            std::string_view name(text,end-text);
            Vec v{load<float>(p+8),load<float>(p+12),load<float>(p+16)};
            if(auditSupport && (name=="Player1" || name=="NPC" || name=="Savepoint" ||
                    name.starts_with("goblin") || name.starts_with("woodelf") || name.starts_with("kelbask"))){
                // Compare the authored position against the same imported
                // patches as gameplay. Never snap an actor to an overhead bridge.
                ++checked;
                auto floor=collision.floorAt(v.x,v.y,v.z,12);
                if(!floor || std::abs(*floor-v.z)>12){
                    ++unsupported;
                    std::fprintf(stderr,"[campaign] unsupported=%.*s at=%.2f,%.2f,%.2f\n",
                        int(name.size()),name.data(),v.x,v.y,v.z);
                }
            }
            if(!v.finite())continue;
            if(donorTerrain){
                if(name=="Ambient_Light")sky.ambient=v;
                if(name=="Directional_Light")sky.direct=v;
                if(name=="Directional_LightD")sky.direction=v;
                if(name=="clearColor"){
                    auto channel=[](float x){return unsigned(std::clamp(x,0.f,255.f));};
                    backdrop=channel(v.x)|(channel(v.y)<<8)|(channel(v.z)<<16);
                }
            }
            if(name=="charAmbient_Light")actors.ambient=v;
            else if(name=="charDirectional_Light")actors.direct=v;
            else if(name=="charDirectional_LightD")actors.direction=v;
            else if(fixtures.size()<512 && (name=="Torch" || name=="Campfire" || name=="Firepot")){
                bool torch=name=="Torch";
                fixtures.push_back({v+Vec{0,0,torch?12.f:6.f},{86,45,16},torch?68.f:92.f});
            }
        }
        // CON decorative torches live after the guest string pool. Older
        // packs and ordinary RTA levels still use the records above.
        if(donorTerrain && size-pool>=8 && !std::memcmp(data+size-4,"CTF1",4)){
            auto n=load<Id>(data+size-8);
            champions::assets::require(n<=(size-pool-8)/12 && n<=512-fixtures.size());
            auto xyz=data+size-8-12*n;
            for(Id i=0;i<n;++i,xyz+=12){
                Vec v{load<float>(xyz),load<float>(xyz+4),load<float>(xyz+8)};
                champions::assets::require(v.finite());
                fixtures.push_back({v+Vec{0,0,12.f},{86,45,16},68.f});
            }
            if(auditSupport)std::fprintf(stderr,"[campaign] native torches=%u\n",n);
        }
        if(auditSupport)std::fprintf(stderr,"[campaign] placements=%u unsupported=%u\n",checked,unsupported);
    }
    std::unordered_map<Id,Id> strips;
    Bank files;
    champions::Scene world;
    std::vector<champions::assets::Texture> maps;
    std::unordered_map<Id,std::vector<unsigned>> mipLevels,normalMaps;
    size_t normalWords{};
    // WORLD cutout draws use LESS 0x2f. Ignore uniform and low-only alpha
    // on ordinary terrain, where the original pass disables alpha testing.
    static constexpr unsigned coverageRef=0x2f;
    void publishTerrain(Id id){
        auto image=maps[id].image();
        images[id]=image;
        bool low=false,high=false;
        for(auto& pixel:image.rgba){
            low|=pixel[3]==0;
            high|=pixel[3]>=64;
            if(low && high)break;
        }
        world.materials[id].cutout=mesh::terrainPass=="native-only" && low && high;
    }
    std::unordered_map<Key,Id> materials;
    Key level=0;
    // Physical locations and compatibility cache IDs never enter the native frame.
    struct Source {Key bank; Id size,entry,instance;};
    std::vector<Source> sources;
    Key sceneName{};
    engine::render::MaterialBindings bindings()const{
        return {sceneName,world.materials,images};
    }
    Id compatibilityKey(Id material)const{return sources[material].instance;}
    std::vector<champions::render::Image> images;
    unsigned next=0,end=0,missing=0,pixels=0,framesAway=0;
    std::vector<Byte> packet;
    static Key area(const Bank::Placement& p){return load<Key>(p.data()+44);}
    champions::render::Image actorImage(Id id){
        if(id>=files.gear.size())return {};
        if(auto tex=find(id))return tex->image();
        auto p=files.gear[id].data();
        auto at=load<Key>(p+24);
        unsigned size=load<unsigned>(p+32);
        if(size<20 || size>(4u<<20) || at>=(Key(1)<<35))return {};
        files.disc.clear();
        unsigned dims=files.extent(at),w=dims&65535,h=dims>>16;
        if(!w || !h || w>1024 || h>1024)return {};
        reserveActor(w*h);
        lastUse[id]=++clock;
        auto& tex=cache[id];
        if(!files.library.image(at,tex,w,h)){
            packet.resize(size);
            if(!files.disc.seekg(at) || !files.disc.read(reinterpret_cast<char*>(packet.data()),size)){
                cache.erase(id);lastUse.erase(id);return {};
            }
            try{tex.load(packet,true);}catch(const std::runtime_error&){tex={};}
        }
        if(mesh::terrainPass=="native-only" && masked(tex.image()))cutouts.insert(id);
        residentPixels+=unsigned(tex.rgba.size());
        return tex.image();
    }
    champions::display::Surface surface(Id id){
        auto image=actorImage(id);
        return {image,cutouts.contains(id)};
    }
    void reset(Key key){
        if(donorTerrain)campaign::levelMusic.stop();
        clearMaterials();
        previewPlan=false;
        textureView.valid=false;
        meshOrder.clear();
        donorTerrain=false;backdrop=0;level=key;sceneName=0;sky={};actors={};fixtures.clear();flames={};strips.clear();depthScale=0;staged.clear();
        drawn=cleared=false;groups.clear();visible.clear();triangles.clear();words=0;
        files.library.collect();files.library.ready.clear();
        collision={};spatial={};world={};world.reset(0);
        fifth::terrain(collision);
        sources.clear();images.clear();maps.clear();mipLevels.clear();normalMaps.clear();normalWords=0;materials.clear();pixels=missing=next=end=0;
    }
    Id material(const Byte* p,Id instance){
        auto at=load<Key>(p+16);
        unsigned size=load<unsigned>(p+24),entry=load<unsigned>(p+40);
        if(!size || size>(8u<<20) || entry>=size || at>=(Key(1)<<35))return champions::none;
        auto [it,fresh]=materials.try_emplace(at+entry,champions::none);
        if(!fresh)return it->second;
        if(maps.size()>=32768)return champions::none;
        files.disc.clear();
        Id dims=files.extent(at+entry),w=dims&65535,h=dims>>16;
        if(!w || !h || w>2048 || h>2048)return champions::none;
        Id id=Id(maps.size());
        world.materials.push_back({id,w,h,false,0,false});
        // Assign slots in authored WORLD order before any streaming or culling.
        sources.push_back({at,size,entry,instance});
        maps.emplace_back();images.emplace_back();
        return it->second=id;
    }
    bool fetch(Id id){
        if(images[id].w)return true;
        const auto& source=sources[id];
        auto at=source.bank;
        unsigned size=source.size,entry=source.entry;
        if(pixels+world.materials[id].width*world.materials[id].height>12u*1024*1024)return false;
        auto& m=world.materials[id];
        if(files.library.image(at+entry,maps[id],m.width,m.height)){
            pixels+=Id(maps[id].rgba.size());publishTerrain(id);return true;
        }
        if(at!=files.previousBank || files.bytes.size()!=size){
            files.previousBank=~Key{};
            files.bytes.resize(size);
            files.disc.clear();
            if(!files.disc.seekg(at) || !files.disc.read(reinterpret_cast<char*>(files.bytes.data()),size))return false;
            files.previousBank=at;
        }
        champions::assets::Texture tex;
        try{tex.terrain(files.bytes,entry,true);}catch(const std::runtime_error&){return false;}
        pixels+=Id(tex.rgba.size());
        maps[id]=std::move(tex);
        publishTerrain(id);
        return true;
    }
    bool collectEnds{};
    std::vector<Vec> localVertices;
    std::vector<unsigned> ends;
    bool append(const Strip& s,unsigned n,const Byte* p,Id instance,Id mat){
        unsigned stride=s.program==0x230?3:4;
        if((s.program!=0x230 && s.program!=0x240) || !s.seams || s.seams>=128)return false;
        int index[84];
        std::fill_n(index,84,-1);
        bool skip[84]{};
        auto place=[&](unsigned a,int v){
            unsigned slot=(a&32767)/stride;
            if(slot>=s.slots || v<0)return false;
            index[slot]=v;skip[slot]=(a&32768)!=0;
            return true;
        };
        auto copy=[&](unsigned a,unsigned b){
            unsigned from=(a&32767)/stride;
            return a==b || (from<s.slots && place(b,index[from]));
        };
        for(unsigned i=0;i<n;i++)if(!place(s.data[2*n+2+i][0],int(i)))return false;
        for(unsigned i=0;i<n;i++){
            auto q=s.data[2*n+2+i];
            if(!copy(q[1],q[2]))return false;
        }
        unsigned extra=s.data[s.seams][0];
        if(extra>=128-s.seams)return false;
        for(unsigned i=1;i<=extra;i++){
            auto q=s.data[s.seams+i];
            if(!copy(q[0],q[1]) || !copy(q[2],q[3]))return false;
        }
        for(unsigned i=0;i<s.slots;i++)if(index[i]<0)return false;
        Vec x{load<float>(p+52),load<float>(p+60),0},y{load<float>(p+56),load<float>(p+64),0};
        if(!(std::abs(x.dot(x)-1)<.002f && std::abs(y.dot(y)-1)<.002f && std::abs(x.dot(y))<.002f))return false;
        auto position=[&](int i){
            auto q=s.data[i];
            auto coord=[&](unsigned j){return std::bit_cast<int>(q[j]+load<unsigned>(p+28+j*4))*.25f;};
            return x*coord(0)+y*coord(1)+Vec{0,0,coord(2)};
        };
        auto image=world.materials[mat];
        Id start=Id(world.vertices.size());
        champions::Mesh mesh{Id(world.indices.size()),0,mat,{},0,instance};
        for(unsigned j=0;j<s.slots;++j){
            Vec pos=position(index[j]);
            if(collectEnds){
                auto q=s.data[index[j]];
                localVertices.push_back({std::bit_cast<int>(q[0])*.25f,std::bit_cast<int>(q[1])*.25f,std::bit_cast<int>(q[2])*.25f});
            }
            mesh.bounds.add(pos);
            float u=std::bit_cast<short>(s.uv[j][0])/(16.f*image.width);
            float v=std::bit_cast<short>(s.uv[j][1])/(16.f*image.height);
            world.vertices.push_back({pos,u,v,{128,128,128,128}});
            if(j<2 || skip[j] || index[j]==index[j-1] || index[j]==index[j-2] || index[j-1]==index[j-2])continue;
            world.indices.insert(world.indices.end(),{start+j-2+j%2,start+j-1-j%2,start+j});
            mesh.count+=3;
        }
        if(!mesh.count){world.vertices.resize(start);if(collectEnds)localVertices.resize(start);return true;}
        world.nodes.push_back({champions::Kind::surface,0,Id(world.meshes.size())});
        world.meshes.push_back(mesh);
        if(collectEnds)ends.push_back(unsigned(world.vertices.size()));
        return true;
    }
    bool restore(unsigned i,Id mat){
        using namespace champions;
        content::Blob data;
        if(!files.library.read(content::terrain|i,data))return false;
        unsigned count;
        if(!data.get(count)||!count||count>64000-world.meshes.size())return false;
        auto p=files.placements[i].data();
        Vec x{load<float>(p+52),load<float>(p+60),0},y{load<float>(p+56),load<float>(p+64),0};
        Vec offset{load<int>(p+28)*.25f,load<int>(p+32)*.25f,load<int>(p+36)*.25f};
        if(!(std::abs(x.dot(x)-1)<.002f && std::abs(y.dot(y)-1)<.002f && std::abs(x.dot(y))<.002f))return false;
        const auto v0=world.vertices.size(),i0=world.indices.size(),m0=world.meshes.size(),n0=world.nodes.size();
        auto read=[&](){
            for(unsigned k=0;k<count;k++){
                unsigned nv,ni;
                if(!data.get(nv)||!data.get(ni)||nv<3||nv>83||!ni||ni%3||ni>3*(nv-2)||world.vertices.size()+nv>3000000)return false;
                auto start=Id(world.vertices.size());
                Mesh m{Id(world.indices.size()),ni,mat,{},0,i+1};
                for(unsigned j=0;j<nv;j++){
                    Vertex v{};
                    if(!data.get(v.position)||!data.get(v.u)||!data.get(v.v)||!v.position.finite()||
                       !std::isfinite(v.u)||!std::isfinite(v.v))return false;
                    Vec local=v.position+offset;
                    v.position=x*local.x+y*local.y+Vec{0,0,local.z};
                    if(!v.position.finite())return false;
                    v.color={128,128,128,128};m.bounds.add(v.position);
                    world.vertices.push_back(v);
                }
                for(unsigned j=0;j<ni;j++){
                    Byte slot;
                    if(!data.get(slot)||slot>=nv)return false;
                    world.indices.push_back(start+slot);
                }
                world.nodes.push_back({Kind::surface,0,Id(world.meshes.size())});
                world.meshes.push_back(m);
            }
            return data.done();
        };
        if(read())return true;
        world.vertices.resize(v0);world.indices.resize(i0);world.meshes.resize(m0);world.nodes.resize(n0);
        return false;
    }
    bool readPlacement(unsigned i){
        auto p=files.placements[i].data();
        auto a=load<Key>(p),b=load<Key>(p+8);
        if(b<=a || b-a>524288 || b>=(Key(1)<<35))return false;
        auto mat=material(p,i+1);
        if(mat==champions::none)return false;
        if(!files.library.entries.empty() && restore(i,mat))return true;
        packet.resize(b-a);
        files.disc.clear();
        if(!files.disc.seekg(a) || !files.disc.read(reinterpret_cast<char*>(packet.data()),packet.size()))return false;
        bool any=false;
        for(unsigned j=0;j+4<=packet.size();j+=4){
            if(packet[j] || packet[j+1]!=128 || packet[j+3]!=105)continue;
            unsigned n=packet[j+2];
            Strip s;
            if(!s.unpack(packet.data()+j+4,unsigned(packet.size())-j-4,n))continue;
            if(world.vertices.size()+s.slots>3000000 || world.meshes.size()>=64000)return false;
            auto index=Id(world.meshes.size());
            if(!append(s,n,p,i+1,mat))return false;
            if(mesh::replaceTerrain && j+4<16384 && index<world.meshes.size())
                strips.emplace((i+1)|(((j+4)/4)<<20),index);
            any=true;
        }
        return any;
    }
    std::unordered_map<Key,Id> areas;
    Id lookup(Key name,Id count,Id table,const std::string& dir,const std::string& iso){
        if(!name)return 0;
        if(!files.attempted)files.open(dir,iso,!mesh::nativeFrame);
        if(areas.empty()){
            for(Id i=0;i<files.placements.size();++i){
                auto& p=files.placements[i];
                auto [it,unique]=areas.emplace(load<Key>(p.data()+68),i+1);
                if(!unique && it->second && area(files.placements[it->second-1])!=area(p))it->second=0;
            }
        }
        auto found=areas.find(name);
        if(found==areas.end() || !found->second)return 0;
        auto p=files.placements[found->second-1].data();
        return load<Id>(p+76)==count && load<Id>(p+80)==table?found->second:0;
    }
    bool donorTerrain=false;
    Id backgroundStart=champions::none;
    void loadCampaignArea(bool forest,const campaign::CaveFloor* cave){
        const auto& entry=campaign::kelethin;
        champions::assets::Asset asset;
        auto trip=forest?entry.destination():nullptr;
        champions::assets::require(!forest || entry.trips.empty() || trip);
        std::ifstream in(os::path(trip?trip->pages.front():cave?cave->terrain:forest?entry.forestTerrain:entry.terrain),std::ios::binary);
        asset.loadTerrain(in);
        backgroundStart=champions::none;
        std::vector<std::string> pages;
        if(trip)pages=trip->pages;
        else if(cave)pages=cave->pages;
        if(pages.empty())pages.push_back(cave?cave->terrain:forest?entry.forestTerrain:entry.terrain);
        const auto backgroundPage=pages.size();
        if(!trip){
            auto file=os::path(pages.front()).parent_path()/("background-"+(cave?cave->slot:std::string(forest?"fay1":"hub"))+".car");
            if(std::ifstream(file,std::ios::binary))pages.push_back(os::utf8(file));
        }
        if(pages.size()>1){
            // CAQ pages have local texture, mesh, vertex and index numbers.
            // Keep one scene and one collision grid for the entire visit.
            asset.vertices.clear();
            auto& dst=asset.scene;
            for(size_t i=1;i<pages.size();++i){
                std::ifstream stream(os::path(pages[i]),std::ios::binary);
                champions::assets::Asset part;
                part.loadTerrain(stream);
                auto& src=part.scene;
                Id vertex=Id(dst.vertices.size()),index=Id(dst.indices.size()),base=Id(asset.textures.size());
                if(i==backgroundPage)backgroundStart=base;
                for(auto m:src.meshes){
                    champions::assets::require(m.material && m.material<=part.textures.size());
                    m.first+=index;
                    m.material+=base;
                    dst.nodes.push_back({champions::Kind::surface,0,Id(dst.meshes.size())});
                    dst.meshes.push_back(m);
                }
                if(base==backgroundStart){
                    // Fade the lowest layers into the area haze, leaving
                    // the crowns darker. Do not relight distant tree cards.
                    champions::Bounds extent;
                    for(auto& v:src.vertices)extent.add(v.position);
                    for(auto& v:src.vertices){
                        float height=(v.position.z-extent.lo.z)/std::max(1.f,extent.hi.z-extent.lo.z);
                        Byte light=Byte(128-42*height);
                        v.color={light,light,light,128};
                    }
                }
                for(auto j:src.indices)dst.indices.push_back(j+vertex);
                dst.vertices.insert(dst.vertices.end(),src.vertices.begin(),src.vertices.end());
                for(size_t j=1;j<src.materials.size();++j){
                    auto mat=src.materials[j];
                    mat.texture+=base;
                    dst.materials.push_back(mat);
                }
                for(auto& texture:part.textures)asset.textures.push_back(std::move(texture));
            }
        }
        if(trip || cave)std::fprintf(stderr,"[travel] visiting %s pages=%zu\n",trip?trip->name.c_str():cave->location.c_str(),pages.size());
        // Asset slot zero is untextured. Live terrain uses dense texture IDs.
        for(auto& m:asset.scene.meshes){
            champions::assets::require(m.material && m.material<=asset.textures.size());
            --m.material;
        }
        asset.scene.materials.erase(asset.scene.materials.begin());
        const auto directory=cave?std::span<const Byte>(cave->archive):forest?std::span<const Byte>(trip?trip->archive:entry.forest):std::span<const Byte>(entry.archive).first(608592);
        champions::assets::require(importCollision(cave?directory.subspan(cave->worldOffset,cave->worldSize):forest?directory.subspan(15616,1495588):directory.subspan(117248,454184)));
        auto count=load<Id>(directory.data());
        champions::assets::require(count<=(directory.size()-4)/12);
        for(Id i=0;i<count;++i){
            auto record=directory.data()+4+i*12;
            auto name=load<Id>(record);
            if(name>directory.size()-11 || std::memcmp(directory.data()+name,"objects.ob",11))continue;
            auto offset=load<Id>(record+4),size=load<Id>(record+8);
            champions::assets::require(offset<=directory.size() && size<=directory.size()-offset);
            importLights(directory.subspan(offset,size));
            break;
        }
        champions::assets::require(sky.valid() && actors.valid());
        world=std::move(asset.scene);
        maps=std::move(asset.textures);
        // Background placements are already far below the walkable layer.
        // Preserve the coverage channel when mixing in the area's haze.
        for(Id i=backgroundStart;i<maps.size();++i)
            for(auto& pixel:maps[i].rgba)for(unsigned k=0;k<3;++k)
                pixel[k]=Byte((pixel[k]+3*((backdrop>>(8*k))&255))/4);
        images.resize(maps.size());
        sources.resize(maps.size());
        for(Id i=0;i<maps.size();++i)publishTerrain(i);
        std::fprintf(stderr,"[campaign] %s meshes=%zu textures=%zu patches=%zu\n",cave?cave->slot.c_str():forest?"Faydark":"Kelethin",
            world.meshes.size(),maps.size(),collision.patches.size());
    }
    void update(Id anchor,const std::string& dir,const std::string& iso){
        if(!anchor){
            if(level && ++framesAway>=30)reset(0);
            return;
        }
        if(!files.attempted)files.open(dir,iso,!mesh::nativeFrame);
        auto& list=files.placements;
        if(anchor>list.size())return;
        framesAway=0;
        auto key=area(list[anchor-1]);
        if(!key)return;
        const auto areaName=load<Key>(list[anchor-1].data()+68);
        const bool forest=areaName==0x31796166; // fay1
        auto cave=campaign::kelethin.cave(areaName);
        bool donor=campaign::kelethin.selected.load() && (areaName==0x627568 || forest || cave);
        if(key!=level || donorTerrain!=donor){
            reset(key);
            donorTerrain=donor;
            if(donor){
                sceneName=forest?0x316b726164796166ull:0x6e696874656c656bull; // faydark1 / kelethin
                if(forest)campaign::kelethin.visitedForest=true;
                if(cave)sceneName=areaName;
                loadCampaignArea(forest,cave);
                campaign::levelMusic.select(areaName);
                return;
            }
            sceneName=load<Key>(list[anchor-1].data()+68);
            auto light=[&](int pos){
                auto p=list[anchor-1].data()+pos;
                return Vec{load<float>(p),load<float>(p+4),load<float>(p+8)};
            };
            sky={light(84),light(96),light(108)};
            if(mesh::terrainPass=="native-only"){
                readLights(list[anchor-1]);
                readCollision(list[anchor-1]);
            }
            next=anchor-1;end=anchor;
            while(next && area(list[next-1])==level)--next;
            while(end<list.size() && area(list[end])==level)++end;
        }
        // The comparison path can stream behind the original display.
        // A direct frame needs the full placement set at first presentation.
        unsigned limit=mesh::terrainPass=="native-only"?65536u:24u;
        constexpr unsigned chunk=256;
        for(unsigned i=0;i<limit && next<end;i++){
            if(i%chunk==0 && limit>=chunk && !files.library.entries.empty()){
                files.library.collect();
                if(end-next>chunk)
                    files.library.prefetch(champions::content::terrain|(next+chunk),end-next-chunk);
            }
            if(!readPlacement(next++))++missing;
            if(next==end && os::env("RTA_ENGINE_STATS")=="1")
                std::fprintf(stderr,"[terrain] meshes=%zu triangles=%zu materials=%zu missing=%u\n",
                    world.meshes.size(),world.indices.size()/3,maps.size(),missing);
            if(next==end && os::env("RTA_ENGINE_STATS")=="1")
                std::fprintf(stderr,"[content] hits=%u misses=%u\n",files.library.hits,files.library.misses);
        }
    }
    // Retire distant textures before decoding any newly required banks.
    champions::SpatialIndex spatial;
    std::vector<Id> nearby;
    std::vector<Byte> needed;
    // As with SpatialIndex, placement bounds and material IDs are immutable
    // between level resets. New streamed meshes invalidate the key by count.
    // Cache only the requested priorities, never the state of the textures.
    struct TextureView {
        champions::Camera camera{};
        Vec center{};
        float scale{},bias{};
        std::size_t meshes{};
        bool valid{};
    } textureView;
    // Only use near-horizontal triangles close to the simulated floor.
    // A bridge or roof above the player must never pull the legs upward.
    float ground(Vec toe,float base,float scale){
        auto contact=world.support(spatial,nearby,toe,base,4*scale);
        if(contact)return contact.height;
        // Missing render triangles are not holes in the authored world.
        // Never snap to a roof outside the normal IK adjustment range.
        return collision.nearbyHeight(toe.x,toe.y,base,4*scale);
    }
    // Projection below rejects depth values below one. A low dialogue
    // camera can see across the entire level in XY. Avoid reserving the
    // terrain cache for meshes entirely beyond its depth range.
    bool inRange(const champions::Bounds& box)const{
        if(depthScale<=0 || depthBias>=1 || (donorTerrain && backgroundStart!=champions::none))return true;
        const auto& z=view.pose.z;
        auto nearest=box.corner((z.x<0?1:0)|(z.y<0?2:0)|(z.z<0?4:0));
        return z.dot(nearest-view.pose.origin)<=depthScale/(1.f-depthBias)+.01f;
    }
    unsigned prepare(Vec center,const champions::Camera* view=nullptr,unsigned limit=12){
        // Preview cameras have no matching disc depth parameters.
        auto onScreen=[&](const champions::Bounds& box){
            return view && (view!=&this->view || inRange(box)) && view->visible(box,{});
        };
        // All trial textures are resident. There are no RTA bank offsets for these maps.
        if(donorTerrain)return 0;
        const bool direct=view==&this->view;
        if(!direct || !textureView.valid || textureView.meshes!=world.meshes.size() ||
           maps.size()!=needed.size() || depthScale!=textureView.scale || depthBias!=textureView.bias ||
           std::memcmp(view,&textureView.camera,sizeof *view) ||
           std::memcmp(&center,&textureView.center,sizeof center)){
            textureView.valid=false;
            needed.assign(maps.size(),0);
            // Max priority per material is independent of traversal order.
            spatial.visit(world.meshes,[&](auto& box){
                auto lo=box.lo-center,hi=box.hi-center;
                return (lo.x<360 && lo.y<360 && lo.z<360 && hi.x>-360 && hi.y>-360 && hi.z>-360)
                    || onScreen(box);
            },[&](Id index){
                auto& m=world.meshes[index];
                if(m.material>=needed.size() || m.material>=world.materials.size())return;
                if(needed[m.material]!=2)needed[m.material]=onScreen(m.bounds)?2:1;
            });
            if(direct)textureView={*view,center,depthScale,depthBias,world.meshes.size(),true};
        }
        // Reserve visible surfaces before spending the texture budget on
        // nearby off-camera casters. Never evict a visible binding for a shadow.
        std::size_t required=0;
        for(Id i=0;i<maps.size();++i)if(needed[i]==2 && !images[i].w)
            required+=world.materials[i].width*world.materials[i].height;
        for(Id i=0;i<maps.size();++i)if(!needed[i] && images[i].w){
            pixels-=Id(maps[i].rgba.size());
            maps[i]={};images[i]={};mipLevels.erase(i);
            if(auto it=normalMaps.find(i);it!=normalMaps.end()){
                normalWords-=it->second.size();normalMaps.erase(it);
            }
        }
        unsigned decoded=0;
        for(Id i=0;i<maps.size() && pixels+required>(12u<<20);++i){
            if(needed[i]!=1 || !images[i].w)continue;
            pixels-=Id(maps[i].rgba.size());
            maps[i]={};images[i]={};mipLevels.erase(i);
            if(auto it=normalMaps.find(i);it!=normalMaps.end()){
                normalWords-=it->second.size();normalMaps.erase(it);
            }
        }
        for(unsigned priority:{2u,1u})
            for(Id i=0;i<maps.size() && limit;++i)if(needed[i]==priority && !images[i].w){
                decoded+=fetch(i);
                --limit;
            }
        return decoded;
    }
    champions::render::Image image(Id instance)const{
        if(!instance || instance>files.placements.size())return {};
        auto& place=files.placements[instance-1];
        if(area(place)!=level)return {};
        auto it=materials.find(load<Key>(place.data()+16)+load<unsigned>(place.data()+40));
        if(it==materials.end() || it->second>=images.size())return {};
        return images[it->second];
    }
    // Resolve an equipment draw from its immutable model and texture pair.
    // Never attach a shared strip to a player when more than one owner matches.
    struct Piece {
        std::vector<Id> keys;
        using UV=std::array<std::uint16_t,2>;
        std::unordered_map<Id,std::vector<UV>> coordinates;
        champions::assets::Texture texture;
        bool used=false;
    };
    std::unordered_map<Id,Piece> pieces;
    std::unordered_map<Id,Id> owners;
    std::unordered_multimap<Key,Id> candidates;
    unsigned wornPixels=0;
    void loadPiece(Piece& piece,const Byte* p){
        auto read=[&](unsigned index){
            Key at=load<Key>(p+index);
            unsigned size=load<unsigned>(p+index+8);
            if(!size || size>(4u<<20) || at>=(Key(1)<<35))return false;
            files.disc.clear();
            packet.resize(size);
            return bool(files.disc.seekg(at) && files.disc.read(reinterpret_cast<char*>(packet.data()),size));
        };
        if(!read(12))return;
        for(unsigned j=0;j+4<=packet.size();j+=4){
            if(packet[j] || packet[j+1]!=128 || packet[j+3]!=105)continue;
            unsigned n=packet[j+2];
            Strip strip;
            if(!strip.unpack(packet.data()+j+4,unsigned(packet.size())-j-4,n))continue;
            Id hash=2166136261u;
            for(unsigned k=0;k<n*6;k++)hash=(hash^packet[j+4+k])*16777619u;
            piece.keys.push_back(hash);
            if(mesh::worldPass){
                auto [it,unique]=piece.coordinates.try_emplace(hash);
                // Two strips with identical positions can have different UV seams.
                if(!unique)it->second.clear();
                else for(unsigned k=0;k<strip.slots;++k)
                    it->second.push_back({strip.uv[k][0],strip.uv[k][1]});
            }
        }
        if(piece.keys.empty() || !read(24))return;
        unsigned width=load<std::uint16_t>(p+8),height=load<std::uint16_t>(p+10);
        if(width>2048 || height>2048 || width*height+wornPixels>(4u<<20))return;
        try{piece.texture.load(packet,true);}catch(const std::runtime_error&){piece.texture={};}
        wornPixels+=unsigned(piece.texture.rgba.size());
    }
    template<class Input> void equipment(const Input* input){
        owners.clear();
        if(!input || !input->wornCount){
            pieces.clear();wornPixels=0;
            return;
        }
        if(candidates.empty())for(Id i=0;i<files.gear.size();i++)
            candidates.emplace(load<Key>(files.gear[i].data()),i);
        for(auto& [id,piece]:pieces)piece.used=false;
        for(unsigned i=0;i<std::min(input->wornCount,64u);++i){
            auto& w=input->worn[i];
            auto [first,last]=candidates.equal_range(Key(w.signature)|(Key(w.sample)<<32));
            for(;first!=last;++first){
                Id id=first->second;
                auto p=files.gear[id].data();
                if(load<std::uint16_t>(p+8)!=w.width || load<std::uint16_t>(p+10)!=w.height)continue;
                if(pieces.size()>=128 && !pieces.contains(id))continue;
                auto [entry,fresh]=pieces.try_emplace(id);
                auto& piece=entry->second;
                if(fresh)loadPiece(piece,p);
                piece.used=true;
                for(Id key:piece.keys){
                    Id ref=(id+1)*4+w.slot;
                    auto [it,unique]=owners.emplace(key,ref);
                    if(!unique && it->second!=ref)it->second=0;
                }
            }
        }
        std::erase_if(pieces,[&](auto& item){
            if(item.second.used)return false;
            wornPixels-=unsigned(item.second.texture.rgba.size());
            return true;
        });
    }
    Id owner(Id source)const{
        auto it=owners.find(source);
        return it!=owners.end()?it->second:0;
    }
    champions::render::Image equipmentImage(Id ref)const{
        auto it=pieces.find(ref/4-1);
        return it==pieces.end()?champions::render::Image{}:it->second.texture.image();
    }
    const Piece::UV* wornUV(Id ref,Id key,Id slot)const{
        if(!ref || slot<3)return nullptr;
        auto piece=pieces.find(ref/4-1);
        if(piece==pieces.end())return nullptr;
        auto& coordinates=piece->second.coordinates;
        auto it=coordinates.find(key);
        if(it==coordinates.end() || slot>it->second.size())return nullptr;
        return it->second.data()+slot-3;
    }
    // Stage the complete strip before taking ownership. Reject near-plane
    // crossings and out-of-range fixed-point vertices as a unit.
    champions::Camera view{};
    float depthScale{},depthBias{};
    unsigned taken{},issued{},suppressed{};
    std::vector<champions::render::Triangle> staged;
    bool projectStrip(Id key,const champions::Camera& camera,float scale,float bias,
                      float cx,float cy,const champions::Material& material){
        staged.clear();
        auto found=strips.find(key);
        if(found==strips.end() || !camera.valid() || !(scale>0))return false;
        auto& m=world.meshes[found->second];
        auto tex=images[m.material];
        if(!tex.w || !tex.h || !material.width || !material.height || !camera.visible(m.bounds,{}))return false;
        for(Id i=m.first;i<m.first+m.count;i+=3){
            champions::render::Triangle triangle{};
            triangle.material=material;
            for(Id j=0;j<3;++j){
                auto& src=world.vertices[world.indices[i+j]];
                auto pos=camera.project(src.position);
                if(!pos.finite() || pos.z<=.1f)return false;
                // Camera::project already applies focal length. The viewport
                // uses a half-line offset independent of the focal lengths.
                float x=pos.x*std::floor(cx);
                float y=pos.y*std::floor(cy);
                float z=scale/pos.z+bias;
                if(!(z>=1 && z<65536 && std::abs(x)<2048 && std::abs(y)<2048))return false;
                // Recover the original 14-bit texel coordinates on the GPU's
                // logical texture page from tightly packed ISO images.
                auto uv=[](float value,Id size,Id page){
                    return float(int(std::round(value*size*16))&16383)/(16.f*page);
                };
                triangle.p[j]={{cx+std::floor(x*16)/16,cy+std::floor(y*16)/16,std::floor(z)},
                               uv(src.u,tex.w,material.width),uv(src.v,tex.h,material.height),src.color,255};
            }
            if(triangle.area()!=0)staged.push_back(triangle);
        }
        return !staged.empty();
    }
    // This list is generated at the frame boundary, before any source draws.
    // Group by native material. Only switch the whole pass once resident.
    struct Group {Id first,count,material;};
    std::vector<Group> groups;
    std::vector<Id> visible;
    // The sort key is (material, authored mesh index). Count once in
    // authored order, then gather visible ranks on every moving-camera pass.
    std::vector<Id> meshOrder,meshRank,materialStarts;
    std::vector<std::uint64_t> visibleRanks;
    void gatherVisible(){
        auto accepts=[&](auto& box){return inRange(box) && view.visible(box,{});};
        const auto& meshes=world.meshes;
        if(meshOrder.size()!=meshes.size() || materialStarts.size()!=world.materials.size()+1){
            // One extra bucket for missing materials. A visible mesh there
            // must still fail the whole pass's residency check below.
            auto bucket=[&](Id i){return std::min<std::size_t>(meshes[i].material,world.materials.size());};
            materialStarts.assign(world.materials.size()+1,0);
            for(Id i=0;i<meshes.size();++i)++materialStarts[bucket(i)];
            Id first=0;
            for(auto& count:materialStarts){
                auto size=count;
                count=first;
                first+=size;
            }
            meshOrder.resize(meshes.size());
            meshRank.resize(meshes.size());
            for(Id i=0;i<meshes.size();++i){
                Id rank=materialStarts[bucket(i)]++;
                meshOrder[rank]=i;
                meshRank[i]=rank;
            }
        }
        visibleRanks.assign((meshes.size()+63)/64,0);
        spatial.visit(meshes,accepts,[&](Id i){
            auto rank=meshRank[i];
            visibleRanks[rank/64]|=std::uint64_t(1)<<(rank%64);
        });
        for(std::size_t i=0;i<visibleRanks.size();++i){
            auto bits=visibleRanks[i];
            while(bits){
                visible.push_back(meshOrder[i*64+std::countr_zero(bits)]);
                bits&=bits-1;
            }
        }
    }
    std::vector<champions::render::Triangle> triangles;
    std::vector<unsigned> triangleIds;
    float focalX{},focalY{};
    bool drawn=false,cleared=false;
    std::size_t words=0;
    // The isolated path publishes immutable world geometry until reset.
    // Reuse only its unshaded projection for the exact same view, revision
    // and terrain lights. Actors, water, shadows and UI still run each tick.
    bool previewPlan{};
    champions::Camera planView{};
    champions::TerrainLights planLights{};
    unsigned planWidth{},planHeight{};
    float planScale{},planBias{};
    std::uint64_t planRevision{};
    void plan(unsigned w,unsigned h,std::uint64_t previewRevision=0){
        drawn=false;cleared=false;
        if(previewRevision && previewPlan && planRevision==previewRevision &&
           planWidth==w && planHeight==h && planScale==depthScale && planBias==depthBias &&
           !std::memcmp(&view,&planView,sizeof view) &&
           !std::memcmp(&localLights,&planLights,sizeof localLights)){
            const auto bound=bindings();
            if(std::all_of(groups.begin(),groups.end(),[&](auto& g){return bound.resident(g.material);}))return;
        }
        previewPlan=false;
        groups.clear();visible.clear();triangles.clear();triangleIds.clear();words=0;
        if(!w || !h || !depthScale || !view.valid())return;
        gatherVisible();
        const auto bound=bindings();
        Id last=champions::none;
        for(auto i:visible){
            auto material=world.meshes[i].material;
            if(material==last && last!=champions::none)continue;
            if(!bound.resident(material)){visible.clear();return;}
            last=material;
        }
        // Adjacent strip triangles share vertices. Scope reuse to this camera
        // and light sample. Colliding indices simply recompute the corner.
        const float nearZ=std::max(.1f,depthScale/(65535.f-depthBias));
        bool background=false;
        auto project=[&](auto& p){
            float z=depthScale/p.z+depthBias;
            p={std::floor(16*w*view.fx*p.x/p.z)/16+w,std::floor(16*h*view.fy*p.y/p.z)/16+h,
               background?std::clamp(std::floor(z),1.f,65535.f):std::min(65535.f,std::floor(z))};
            return p.finite() && p.z>=1 && std::abs(p.x)<32768 && std::abs(p.y)<32768;
        };
        std::array<Id,128> tags{};
        std::array<champions::render::Corner,128> prepared;
        for(auto i:visible){
            auto& m=world.meshes[i];
            auto mat=world.materials[m.material];
            background=donorTerrain && m.material>=backgroundStart;
            if(groups.empty() || groups.back().material!=m.material){
                groups.push_back({Id(triangles.size()),0,m.material});
                words+=1+images[m.material].rgba.size();
            }
            using Corner=champions::render::Corner;
            auto emit=[&](const Corner& a,const Corner& b,const Corner& c,Id index){
                auto u=b.screen-a.screen,v=c.screen-a.screen;
                if(!(u.x*v.y-u.y*v.x))return true;
                if(triangles.size()>=131072){groups.clear();triangles.clear();return false;}
                triangles.push_back({{a,b,c},mat});
                triangleIds.push_back(index);
                ++groups.back().count;
                return true;
            };
            for(Id j=m.first;j<m.first+m.count;j+=3){
                const auto* ids=world.indices.data()+j;
                // Only reuse projected vertices for fully inside triangles.
                // A near-plane crossing must interpolate in camera space.
                bool inside=true;
                for(int k=0;k<3;k++){
                    const Id id=ids[k],slot=id%tags.size();
                    if(tags[slot]!=id+1){
                        auto& v=world.vertices[id];
                        auto& corner=prepared[slot];
                        corner={view.pose.inverseRigid(v.position),v.u,v.v,terrainColor(v),255};
                        tags[slot]=0;
                        if(!(corner.screen.z>=nearZ)){inside=false;break;}
                        if(!project(corner.screen)){inside=false;break;}
                        tags[slot]=id+1;
                    }
                }
                // Assemble directly from the scratch cache. A later corner
                // may have displaced either of the first two cached slots.
                const auto s0=ids[0]%tags.size(),s1=ids[1]%tags.size(),s2=ids[2]%tags.size();
                if(inside && tags[s0]==ids[0]+1 && tags[s1]==ids[1]+1){
                    if(!emit(prepared[s0],prepared[s1],prepared[s2],j))return;
                    continue;
                }
                Corner corners[3],clip[4];
                unsigned n=0;
                bool valid=true;
                for(int k=0;k<3;k++){
                    auto& v=world.vertices[ids[k]];
                    corners[k]={view.pose.inverseRigid(v.position),v.u,v.v,terrainColor(v),255};
                }
                for(int k=0;k<3;k++){
                    auto a=corners[k],b=corners[(k+1)%3];
                    bool in=a.screen.z>=nearZ;
                    if(in)clip[n++]=a;
                    if(in==(b.screen.z>=nearZ))continue;
                    float f=(nearZ-a.screen.z)/(b.screen.z-a.screen.z);
                    a.screen=a.screen+(b.screen-a.screen)*f;
                    a.screen.z=nearZ;
                    a.u+=f*(b.u-a.u);a.v+=f*(b.v-a.v);
                    for(int ch=0;ch<4;ch++)
                        a.color[ch]=std::uint8_t(std::clamp(a.color[ch]+f*(b.color[ch]-a.color[ch])+.5f,0.f,255.f));
                    clip[n++]=a;
                }
                for(unsigned k=0;k<n;k++)valid&=project(clip[k].screen);
                if(!valid)continue;
                for(unsigned k=2;k<n;k++){
                    if(!emit(clip[0],clip[k-1],clip[k],j+k-2))return;
                }
            }
        }
        if(previewRevision && !triangles.empty()){
            previewPlan=true;
            planView=view;planLights=localLights;
            planWidth=w;planHeight=h;
            planScale=depthScale;planBias=depthBias;planRevision=previewRevision;
        }
    }
    void render(champions::render::Target& target,const champions::Camera& camera)const{
        target.draw(world,camera,images);
    }
};
inline thread_local Terrain terrain;
}
