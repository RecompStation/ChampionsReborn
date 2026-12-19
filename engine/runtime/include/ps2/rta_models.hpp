#pragma once
#include "ps2/rta_live.hpp"
#include "ps2/rta_bridge.hpp"

namespace ps2::live {
// Resolve a part once against the local disc, then use the complete ISO
// strip list. The graphics thread never reads an uploaded joint palette.
struct ModelAssets {
    struct Piece {
        Strip strip;unsigned count;
        mutable std::shared_ptr<const champions::display::Geometry> mesh;
        mutable unsigned key{};
    };
    static bool restore(Piece& piece,Bank& bank){
        using namespace champions;
        content::Blob b;
        auto& s=piece.strip;
        if(!bank.library.read(content::model|s.location,b))return false;
        unsigned n,slots,program,key;
        if(!b.get(n)||n!=piece.count||!b.get(slots)||slots<3||slots>83||!b.get(program)||
           (program!=0x210 && program!=0x220)||!b.get(key))return false;
        auto geometry=std::make_shared<display::Geometry>();
        geometry->points.resize(slots);
        for(unsigned j=0;j<slots;j++){
            Byte restart;
            auto& v=geometry->points[j];
            if(!b.get(v)||!b.get(s.uv[j])||!b.get(restart)||restart>1||!v.normal.finite()||v.point[3]!=1)return false;
            for(auto f:v.point)if(!std::isfinite(f))return false;
            unsigned total=0;
            for(unsigned k=0;k<32;k+=8)total+=(v.weights>>k)&255;
            if(total!=255 || (v.joints&0xc0c0c0c0u))return false;
            if(j>=2 && !restart)geometry->indices.insert(geometry->indices.end(),{j-2+(j&1),j-1-(j&1),j});
        }
        if(!b.done())return false;
        s.slots=slots;s.program=program;piece.key=key;piece.mesh=geometry;
        return true;
    }
    struct Entry {
        bridge::Models::Part key;
        std::vector<Piece> pieces;
        unsigned material=champions::none;
    };
    static unsigned archiveMaterial(Bank& bank,unsigned last,unsigned signature){
        auto base=load<Key>(bank.gear[last].data()+12);
        for(unsigned i=last;;--i){
            auto p=bank.gear[i].data();
            if(load<Key>(p+12)!=base)break;
            auto address=load<Key>(p+24);
            if(load<unsigned>(p+32)>=768 && address<(Key(1)<<35)){
                Byte sample[256];
                bank.disc.clear();
                if(bank.disc.seekg(address+512) && bank.disc.read(reinterpret_cast<char*>(sample),sizeof sample)){
                    unsigned h=2166136261u;
                    for(auto b:sample)h=(h^b)*16777619u;
                    if(h==signature)return i;
                }
            }
            if(!i || last-i>=63)break;
        }
        return champions::none;
    }
    std::unordered_map<Key,Entry> entries;
    unsigned total{};
    struct Palette {
        std::array<float,16> base;
        std::vector<bridge::Models::Joint> joints;
        std::shared_ptr<champions::display::Rig> result;
        unsigned frame{};
    };
    std::unordered_map<Key,Palette> palettes;
    void reset(){entries.clear();total=0;palettes.clear();}
    static bool fromLibrary(Bank& bank,Key at,unsigned kind,Entry& e){
        auto& segments=bank.segments;
        auto it=std::lower_bound(segments.begin(),segments.end(),at+8,
            [](auto& s,Key addr){return s.location<addr;});
        if(it==segments.end() || it->location!=at+8 ||
           it->signature!=champions::content::check(e.key.prefix,64))return false;
        for(;it!=segments.end() && it->location<at+e.key.bytes;++it){
            if((it->location-at-8)%16)continue;
            if(e.pieces.size()>=2048)return false;
            Piece piece{};
            piece.strip.location=it->location;piece.strip.kind=kind;piece.count=it->count;
            if(!restore(piece,bank))return false;
            e.pieces.push_back(std::move(piece));
        }
        return !e.pieces.empty();
    }
    const Entry* resolve(Bank& bank,const bridge::Models::Part& part){
        auto p=part.prefix;
        unsigned n=p[0];
        if(n<3 || n>41 || !part.bytes || part.bytes>1048576)return nullptr;
        Key hash=part.bytes^part.variant;
        for(auto byte:part.prefix)hash=(hash^byte)*1099511628211ull;
        if(auto it=entries.find(hash);it!=entries.end()){
            auto& key=it->second.key;
            return key.variant==part.variant && key.bytes==part.bytes && !std::memcmp(key.prefix,p,64)?&it->second:nullptr;
        }
        Key key=Key(n)<<48;
        for(unsigned j=0;j<3;++j)
            key|=Key((load<unsigned short>(p+14+2*j)-load<unsigned short>(p+8+2*j))&65535)<<(16*j);
        auto it=std::lower_bound(bank.records.begin(),bank.records.end(),key,
            [](auto& r,Key value){return load<Key>(r.data())<value;});
        // First try the instance-specific disc pair. Unindexed NPC variants
        // can still use the model's own archive texture.
        auto begin=it;
        for(unsigned pass=part.variant?0:1;pass<2;pass++){
            it=begin;
            // Repeated first edges are common. Search the bounded bucket
            // once per distinct extent instead of stopping at the 32nd probe.
            Key previous=~Key{};
            unsigned scanned=0;
            for(;it!=bank.records.end() && load<Key>(it->data())==key && scanned++<4096;++it){
                auto at=load<Key>(it->data()+8);
                auto kind=(*it)[19];
                if(kind<1 || kind>2 || at<8 || at>=(Key(1)<<35))continue;
                if(at==previous)continue;
                previous=at;
                at-=8;
                auto end=std::upper_bound(bank.gear.begin(),bank.gear.end(),at,
                    [](Key value,const Bank::Gear& g){return value<load<Key>(g.data()+12);});
                if(end==bank.gear.begin())continue;
                auto row=(end-1)->data();
                if(at-load<Key>(row+12)+part.bytes>load<unsigned>(row+20))continue;
                if(!pass && kind==2 && load<Key>(row)!=part.variant)continue;
                if((load<Key>(row)==0)!=(kind==1))continue;
                unsigned material=champions::none;
                if(kind==1 && (part.variant>>32)){
                    material=archiveMaterial(bank,unsigned(end-bank.gear.begin()-1),unsigned(part.variant>>32));
                    if(!pass && material==champions::none)continue;
                }
                Entry e{part,{}};
                e.material=material;
                if(!fromLibrary(bank,at,kind,e)){
                    e.pieces.clear();
                    Byte header[64];
                    bank.disc.clear();
                    if(!bank.disc.seekg(at) || !bank.disc.read(reinterpret_cast<char*>(header),64) ||
                       std::memcmp(header,p,64))continue;
                    std::vector<Byte> bytes(part.bytes);
                    if(!bank.disc.seekg(at) || !bank.disc.read(reinterpret_cast<char*>(bytes.data()),bytes.size()))continue;
                    for(unsigned offset=0;offset+8<part.bytes;offset+=16){
                        auto ptr=bytes.data()+offset;
                        unsigned count=ptr[0];
                        if(count<3 || count>41 || load<unsigned>(ptr)!=(0x04000000u|count) ||
                            load<unsigned>(ptr+4)!=(0x69008000u|(count<<16)))continue;
                        Piece piece{};
                        piece.strip.location=at+offset+8;piece.strip.kind=kind;piece.count=count;
                        if(!restore(piece,bank) && !piece.strip.unpack(ptr+8,part.bytes-offset-8,count))continue;
                        e.pieces.push_back(piece);
                        if(e.pieces.size()>2048)return nullptr;
                    }
                }
                if(e.pieces.empty())continue;

                if(total+e.pieces.size()>8192 || entries.size()>=512)reset();
                total+=unsigned(e.pieces.size());
                return &entries.emplace(hash,std::move(e)).first->second;
            }
        }
        return nullptr;
    }
    static bool palette(float (&out)[64][16],const bridge::Models& data,unsigned index){
        if(index>=data.poses || index>=std::size(data.pose))return false;
        auto& pose=data.pose[index];
        if(pose.count>64 || pose.first>1024 || pose.first+pose.count>data.joints || data.joints>1024)return false;
        // A rigid attachment can keep an arbitrary skeleton slot in
        // its weight stream. All slots share the single object transform.
        for(unsigned i=0;i<(pose.count?pose.count:64u);i++){
            for(unsigned k=0;k<4;k++)for(unsigned axis=0;axis<4;axis++){
                float value=pose.base[k*4+axis];
                if(pose.count){
                    value=k==3?pose.base[12+axis]:0.f;
                    auto b=data.joint[pose.first+i].m;
                    for(unsigned j=0;j<3;j++)value+=pose.base[4*j+axis]*(b[4*j+k]/(k==3?64.f:4096.f));
                }
                out[i][4*k+axis]=value;
            }
        }
        return true;
    }
    template<class Emit> void draw(Bank& bank,const bridge::Models& data,Emit emit,unsigned frame,bool stats){
        std::erase_if(palettes,[&](auto& it){return frame-it.second.frame>1;});
        unsigned bound=0,issued=0,attempts=0,last=~0u;
        std::shared_ptr<champions::display::Rig> rig;
        for(unsigned i=0;i<data.parts && i<256 && attempts<8192;i++){
            auto& part=data.part[i];
            if(part.pose!=last){
                last=~0u;
                if(part.pose>=data.poses || part.pose>=std::size(data.pose))continue;
                const auto& p=data.pose[part.pose];
                if(p.count>64 || p.first>1024 || p.first+p.count>data.joints || data.joints>1024)continue;
                auto id=data.identity[part.pose];
                auto* cache=id && p.count?&palettes[id]:nullptr;
                if(cache && cache->result && cache->joints.size()==p.count &&
                   !std::memcmp(cache->base.data(),p.base,sizeof p.base) &&
                   !std::memcmp(cache->joints.data(),data.joint+p.first,p.count*sizeof(*data.joint))){
                    rig=cache->result;
                }else{
                    rig=std::make_shared<champions::display::Rig>();
                    if(!palette(rig->bones,data,part.pose))continue;
                    if(cache){
                        std::copy_n(p.base,16,cache->base.begin());
                        cache->joints.assign(data.joint+p.first,data.joint+p.first+p.count);
                        cache->result=rig;
                    }
                }
                if(cache)cache->frame=frame;
                last=part.pose;
            }
            auto entry=resolve(bank,part);
            if(!entry){
                if(stats && frame%100==0)
                    std::fprintf(stderr,"[asset-miss] part=%u pose=%u bones=%u bytes=%u first=%08x second=%08x variant=%llx\n",
                                 i,last,data.pose[last].count,part.bytes,load<unsigned>(part.prefix),
                                 load<unsigned>(part.prefix+4),static_cast<unsigned long long>(part.variant));
                continue;
            }
            ++bound;
            for(auto& piece:entry->pieces){
                if(++attempts>8192)break;
                Draw draw{};
                auto& strip=piece.strip;
                const bool native=mesh::terrainPass=="native-only";
                std::shared_ptr<champions::display::Geometry> imported;
                if(native && piece.mesh){
                    draw.kind=strip.kind;
                    draw.stride=strip.program==0x220?4:3;
                    draw.projected.slots=strip.slots;
                    draw.projected.key=piece.key;
                    for(unsigned j=0;j<strip.slots;j++)
                        if(!piece.mesh->points[j].project(rig->bones,draw.projected.clip[j],draw.normals[j])){
                            draw.kind=0;break;
                        }
                }else{
                    if(native){
                        imported=std::make_shared<champions::display::Geometry>();
                        imported->points.resize(84);
                    }
                    draw.bind(strip,reinterpret_cast<const Byte*>(rig->bones),256,piece.count,strip.program,
                              nullptr,nullptr,imported?imported->points.data():nullptr);
                }
                ResidentBatch batch{};
                if(draw.kind && draw.projectStrip(true) && batch.assemble(strip,draw,piece.count,bank,piece.mesh.get())){
                    if(entry->material!=champions::none)batch.material=entry->material;
                    // Body sheets use alpha for highlights. A hair or armour
                    // part may share the pose, but also carries a model key.
                    auto kind=data.entity[part.pose].kind;
                    batch.opaqueSkin=native && part.variant && !unsigned(part.variant) &&
                        (kind==champions::EntityKind::player || kind==champions::EntityKind::preview);
                    if(imported){
                        imported->points.resize(batch.count);
                        for(unsigned j=2;j<batch.count;j++)if(!batch.corners[j].restart)
                            imported->indices.insert(imported->indices.end(),{j-2+(j&1),j-1-(j&1),j});
                        piece.mesh=imported;
                        piece.key=batch.key;
                    }
                    batch.owner=data.owner(part.pose);
                    batch.geometry=strip.location;
                    if(native && !batch.sky)batch.instance={piece.mesh,rig};
                    emit(batch);
                    ++issued;
                }else if(stats && frame%100==0){
                    std::fprintf(stderr,"[model-miss] part=%u pose=%u bones=%u kind=%u program=%x slots=%u key=%llx\n",
                        i,last,data.pose[last].count,draw.kind,strip.program,strip.slots,
                        static_cast<unsigned long long>(strip.location));
                }
            }
        }
        if(stats && (bound!=data.parts || data.rejected || issued!=attempts || frame%10==0))
            std::fprintf(stderr,"[models] frame=%u poses=%u joints=%u parts=%u/%u rejected=%u batches=%u/%u\n",
                frame,data.poses,data.joints,bound,data.parts,data.rejected,issued,attempts);
    }
};
}
