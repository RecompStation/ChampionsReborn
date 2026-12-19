#pragma once
#include "rta_terrain.hpp"
#include "rta_models.hpp"

namespace ps2::live {
int cook(const std::string& dir,const std::string& iso,const std::string& path){
    namespace db=champions::content;
    try{
        auto owner=std::make_unique<Terrain>();
        auto& t=*owner;t.collectEnds=true;
        auto& bank=t.files;
        bank.open(dir,iso,false,false);
        if(bank.gear.empty() || bank.placements.empty())return 2;
        db::Writer out(os::path(path),bank.digest);
        bool full=os::env("RTA_FULL_CONTENT")=="1";
        unsigned surfaces=0,textures=0,models=0;
        auto image=[&](Key key,const champions::assets::Texture& tex){
            if(!tex.width || tex.rgba.empty() || out.seen.contains(db::texture|key))return;
            db::Blob b;b.image(tex);out.add(db::texture|key,b);++textures;
        };
        for(unsigned i=0;i<bank.placements.size();++i){
            auto p=bank.placements[i].data();
            if(i==0 || t.area(bank.placements[i])!=t.level)t.reset(t.area(bank.placements[i]));
            t.localVertices.clear();t.ends.clear();t.world.meshes.clear();t.world.nodes.clear();t.world.vertices.clear();t.world.indices.clear();
            if(!t.readPlacement(i))continue;
            auto k=load<Key>(p+16)+load<unsigned>(p+40);
            if(full && !out.seen.contains(db::texture|k)){
                auto id=t.materials.at(k);
                if(t.fetch(id)){
                    image(k,t.maps[id]);t.maps[id]={};t.images[id]={};t.pixels=0;
                }
            }
            if(t.world.meshes.empty())continue;
            db::Blob b;b.put(unsigned(t.world.meshes.size()));
            unsigned start=0;
            for(unsigned j=0;j<t.world.meshes.size();j++){
                auto& m=t.world.meshes[j];
                unsigned end;
                // The next triangle need not start on slot zero. Keep the
                // original bounds and seam slots even for degenerate vertices.
                end=t.ends[j];
                b.put(end-start);b.put(m.count);
                for(unsigned v=start;v<end;v++){
                    auto& x=t.world.vertices[v];b.put(t.localVertices[v]);b.put(x.u);b.put(x.v);
                }
                for(unsigned v=0;v<m.count;v++)b.put(Byte(t.world.indices[m.first+v]-start));
                start=end;
            }
            out.add(db::terrain|i,b);++surfaces;
        }
        std::fprintf(stderr,"[content] terrain=%u images=%u\n",surfaces,textures);
        for(unsigned i=0;i<bank.gear.size();i++){
            auto p=bank.gear[i].data();
            auto k=load<Key>(p+24);
            bank.extent(k);
            if((full || load<unsigned>(p+32)<=8192) && !out.seen.contains(db::texture|k) && t.actorImage(i).w)image(k,t.cache.at(i));
        }
        alignas(16) float basis[64][16]{};
        for(auto& m:basis)m[0]=m[5]=m[10]=m[15]=m[11]=1;
        std::vector<Key> locations;
        for(auto& r:bank.records)if(r[19]==1 || r[19]==2)locations.push_back(load<Key>(r.data()+8));
        std::sort(locations.begin(),locations.end());
        db::Blob table,segments;
        for(auto [at,dims]:bank.dimensions){table.put(at);table.put(dims);}
        out.add(db::materials,table);
        Byte raw[4096];
        for(auto at:locations){
            if(at<8 || out.seen.contains(db::model|at))continue;
            bank.disc.clear();
            if(!bank.disc.seekg(at-8) || !bank.disc.read(reinterpret_cast<char*>(raw),sizeof raw))continue;
            unsigned count=raw[0];
            if(load<unsigned>(raw)!=(0x04000000u|count))continue;
            Strip strip{};
            if(!strip.unpack(raw+8,sizeof(raw)-8,count) || (strip.program!=0x210 && strip.program!=0x220))continue;
            auto row=std::upper_bound(bank.gear.begin(),bank.gear.end(),at,
                [](Key addr,const Bank::Gear& g){return addr<load<Key>(g.data()+12);});
            if(row==bank.gear.begin())continue;
            strip.kind=load<Key>((row-1)->data())?2:1;
            strip.location=at;
            Draw draw{};
            champions::display::Influence points[84]{};
            draw.bind(strip,reinterpret_cast<const Byte*>(basis),256,count,strip.program,nullptr,nullptr,points);
            ActorBatch batch{};
            if(!draw.kind || !draw.projectStrip(true) || !batch.assemble(strip,draw,count,bank))continue;
            db::Blob b;b.put(count);b.put(strip.slots);b.put(strip.program);b.put(batch.key);
            for(unsigned i=0;i<strip.slots;i++){
                auto& c=batch.corners[i];
                b.put(points[i]);b.put(c.u);b.put(c.v);b.put(Byte(c.restart));
            }
            segments.put(at);segments.put(db::check(raw,64));segments.put(count);
            out.add(db::model|at,b);++models;
        }
        out.add(db::parts,segments);
        std::ifstream ranges(os::path(path).parent_path()/"clips.bin",std::ios::binary);
        Key offset;
        unsigned length;
        db::Bytes bytes;
        while(ranges.read(reinterpret_cast<char*>(&offset),8) && ranges.read(reinterpret_cast<char*>(&length),4)){
            if(length<20 || length>262144 || offset>=(1ull<<35))continue;
            bytes.resize(length);bank.disc.clear();
            if(!bank.disc.seekg(offset)||!bank.disc.read(reinterpret_cast<char*>(bytes.data()),length))continue;
            db::Clip clip;
            champions::animation::Rig rig;
            if(!clip.identify(bytes,0)||!rig.load(bytes))continue;
            db::Blob payload;clip.store(payload,rig);
            champions::animation::Rig restored;
            if(!clip.restore(payload,restored))return 4;
            unsigned slot=0;
            while(slot<256 && out.seen.contains(clip.variant(slot)) &&
                  !out.matches(clip.variant(slot),payload))++slot;
            if(slot<256)out.add(clip.variant(slot),payload);
            else std::fprintf(stderr,"[content] clip bucket full, using live decoder\n");
        }
        out.finish();
        std::fprintf(stderr,"[content] terrain=%u textures=%u models=%u records=%zu\n",surfaces,textures,models,out.rows.size());
        return surfaces && textures?0:3;
    }catch(const std::exception& e){
        std::fprintf(stderr,"[content] import failed: %s\n",e.what());return 1;
    }
}
}
