#pragma once
#include "ps2/rta_pack_art.hpp"
#include <map>
#include "ps2/rta_live.hpp"
#include "ps2/rta_bridge.hpp"

namespace ps2::live {
// Resolve a part once against the local disc, then use the complete ISO
// strip list. The graphics thread never reads an uploaded joint palette.
struct ModelAssets {
    // A fifth-seat visual carries the disc lookup key and signature only.
    // Local parts still require the original byte-for-byte match.
    static unsigned prefixSignature(const bridge::Models::Part& part){
        return part.castSeat==5?load<unsigned>(part.prefix+4):champions::content::check(part.prefix,64);
    }
    static bool matchesPrefix(const bridge::Models::Part& part,const Byte* bytes){
        if(part.castSeat==5)return champions::content::check(bytes,64)==prefixSignature(part);
        return !std::memcmp(bytes,part.prefix,64);
    }
    struct Piece {
        Strip strip;unsigned count;
        mutable std::shared_ptr<const champions::display::Geometry> mesh;
        mutable ActorBatch::Topology topology;
        mutable unsigned key{};
        mutable unsigned source=champions::none;
    };
    // Both native.pack and disc fallback converge before the mesh is shared.
    static bool finishMesh(champions::display::Geometry& mesh,const Strip& strip){
        mesh.texels.reserve(mesh.points.size());
        for(unsigned i=0;i<mesh.points.size();i++)
            mesh.texels.push_back({(strip.uv[i][0]&16383)/16.f,(strip.uv[i][1]&16383)/16.f});
        return mesh.seal([](auto& key,const auto& vertex){
            for(float v:vertex.point)key.scalar(v);
            key.add(vertex.joints);key.add(vertex.weights);
            key.scalar(vertex.normal.x);key.scalar(vertex.normal.y);key.scalar(vertex.normal.z);
        });
    }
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
        if(!b.done() || !finishMesh(*geometry,s) || !piece.topology.prepare(*geometry))return false;
        s.slots=slots;s.program=program;piece.key=key;piece.mesh=geometry;
        return true;
    }
    struct Entry {
        bridge::Models::Part key;
        std::vector<Piece> pieces;
        unsigned material=champions::none;
        bool exactEquipment{};
        mutable bool checkedNormals{};
    };
    // Some strip restarts reuse the normal from a different UV island
    // (e.g. the underside of the jaw on a neck strip). Only borrow a
    // matching corner from this same surface when the existing normal is
    // nearly tangent and the replacement fits every incident face.
    static void checkNormals(const Entry& entry){
        using namespace champions;
        using Mesh=display::Geometry;
        if(entry.checkedNormals)return;
        for(auto& p:entry.pieces)if(!p.mesh || p.source==none)return;
        entry.checkedNormals=true;
        auto key=[](const Piece& p,unsigned i){
            auto& v=p.mesh->points[i];
            auto uv=p.mesh->texels[i];
            return std::array<unsigned,8>{p.source,v.joints,v.weights,
                std::bit_cast<unsigned>(v.point[0]),std::bit_cast<unsigned>(v.point[1]),
                std::bit_cast<unsigned>(v.point[2]),std::bit_cast<unsigned>(uv.u),std::bit_cast<unsigned>(uv.v)};
        };
        auto position=[](auto& v){return Vec{v.point[0],v.point[1],v.point[2]};};
        struct Candidate {Vec normal{};bool conflict{};};
        std::map<std::array<unsigned,8>,Candidate> candidates;
        for(auto& p:entry.pieces){
            auto& m=*p.mesh;
            for(unsigned j=0;j<m.indices.size();j+=3){
                auto a=position(m.points[m.indices[j]]);
                auto b=position(m.points[m.indices[j+1]]);
                auto c=position(m.points[m.indices[j+2]]);
                auto face=(b-a).cross(c-a).unit();
                for(unsigned k=0;k<3;k++){
                    unsigned i=m.indices[j+k];
                    auto n=m.points[i].normal;
                    if(std::abs(n.unit().dot(face))<.9f)continue;
                    auto [it,added]=candidates.try_emplace(key(p,i),Candidate{n});
                    if(!added && n.unit().dot(it->second.normal.unit())<.999f)it->second.conflict=true;
                }
            }
        }
        for(auto& p:entry.pieces){
            auto& m=*p.mesh;
            std::shared_ptr<Mesh> copy;
            for(unsigned i=0;i<m.points.size();i++){
                auto it=candidates.find(key(p,i));
                if(it==candidates.end() || it->second.conflict)continue;
                auto n=m.points[i].normal.unit(),alt=it->second.normal.unit();
                if(n.dot(n)<.9f || n.dot(alt)>.5f)continue;
                bool valid=false;
                for(unsigned j=0;j<m.indices.size();j+=3){
                    auto t=&m.indices[j];
                    if(t[0]!=i && t[1]!=i && t[2]!=i)continue;
                    auto a=position(m.points[t[0]]),b=position(m.points[t[1]]),c=position(m.points[t[2]]);
                    auto face=(b-a).cross(c-a).unit();
                    valid=std::abs(n.dot(face))<.55f && std::abs(alt.dot(face))>.72f;
                    if(!valid)break;
                }
                if(!valid)continue;
                if(!copy)copy=std::make_shared<Mesh>(m);
                copy->points[i].normal=it->second.normal;
            }
            if(copy){
                copy->texels.clear();
                if(finishMesh(*copy,p.strip) && p.topology.prepare(*copy))p.mesh=copy;
            }
        }
    }
    // Several body parts share one archive. Only read each palette once,
    // even when searching for a different skin or hair colour.
    struct PaletteSignature { unsigned standard,appearance; };
    std::unordered_map<unsigned,PaletteSignature> signatures;
    unsigned archiveMaterial(Bank& bank,unsigned last,unsigned signature){
        auto base=load<Key>(bank.gear[last].data()+12);
        for(unsigned i=last;;--i){
            auto p=bank.gear[i].data();
            if(load<Key>(p+12)!=base)break;
            auto address=load<Key>(p+24);
            if(load<unsigned>(p+32)>=768 && address<(Key(1)<<35)){
                // Resolve both the standard sample and the extended appearance
                // palette without changing the on-disk index format.
                Byte sample[1616];
                const bool extended=load<unsigned>(p+32)>=1616;
                auto it=signatures.find(i);
                if(it==signatures.end()){
                    bank.disc.clear();
                    if(bank.disc.seekg(address+(extended?0:512)) &&
                       bank.disc.read(reinterpret_cast<char*>(sample),extended?sizeof sample:256)){
                        auto h=champions::content::check(sample+(extended?512:0),256);
                        it=signatures.emplace(i,PaletteSignature{h,extended?champions::appearanceSample(sample):0}).first;
                    }
                }
                if(it!=signatures.end() && (it->second.standard==signature ||
                    (extended && it->second.appearance==signature)))return i;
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
           it->signature!=prefixSignature(e.key))return false;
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
    static Key partKey(const bridge::Models::Part& part){
        Key hash=part.bytes^part.variant^(Key(part.tailOffset)<<32)^part.tailSignature^part.appearanceMesh;
        for(auto byte:part.prefix)hash=(hash^byte)*1099511628211ull;
        return hash;
    }
    const Entry* cached(const bridge::Models::Part& part,Key hash)const{
        auto it=entries.find(hash);
        if(it==entries.end())return nullptr;
        auto& key=it->second.key;
        return key.variant==part.variant && key.bytes==part.bytes && key.appearanceMesh==part.appearanceMesh &&
               key.tailOffset==part.tailOffset && key.tailSignature==part.tailSignature &&
               !std::memcmp(key.prefix,part.prefix,64)?&it->second:nullptr;
    }
    const Entry* resolve(Bank& bank,const bridge::Models::Part& part){
        auto p=part.prefix;
        unsigned n=p[0];
        if(n<3 || n>41 || !part.bytes || part.bytes>1048576)return nullptr;
        Key hash=partKey(part);
        if(entries.contains(hash))return cached(part,hash);
        Key key=Key(n)<<48;
        for(unsigned j=0;j<3;++j)
            key|=Key((load<unsigned short>(p+14+2*j)-load<unsigned short>(p+8+2*j))&65535)<<(16*j);
        auto it=std::lower_bound(bank.records.begin(),bank.records.end(),key,
            [](auto& r,Key value){return load<Key>(r.data())<value;});
        // First try the instance-specific disc pair. Unindexed NPC variants
        // can still use the model's own archive texture.
        auto begin=it;
        // Prefer a complete match in the prepared strip index. Preserve
        // the prior texture and prefix fallbacks for older content caches.
        const bool anchored=part.tailOffset && !bank.segments.empty();
        unsigned skin=champions::none;
        for(unsigned pass=part.variant?0:1;pass<(anchored || part.appearanceMesh?3u:2u);pass++){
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
                if(part.appearanceMesh && pass<2){
                    // SELECT chooses style and colour independently. High Elf
                    // hair 2c has the dark palette but different bone indices
                    // from the selected style. Keep its colour for pass two.
                    if(kind!=1)continue;
                    Byte sample[bridge::Models::Part::appearanceBytes];
                    unsigned size=std::min(part.bytes,part.appearanceBytes);
                    bank.disc.clear();
                    if(!bank.disc.seekg(at) || !bank.disc.read(reinterpret_cast<char*>(sample),size) ||
                       !matchesPrefix(part,sample))continue;
                    if(!pass && skin==champions::none)skin=material;
                    if(champions::content::check(sample,size)!=part.appearanceMesh)continue;
                    if(pass && material==champions::none)material=skin;
                }
                if(anchored && pass<2){
                    // A different body archive can own the equipped skin.
                    // Keep the verified material independently of geometry.
                    if(!pass && material!=champions::none && skin==champions::none){
                        auto first=std::lower_bound(bank.segments.begin(),bank.segments.end(),at+8,
                            [](const auto& s,Key addr){return s.location<addr;});
                        if(first!=bank.segments.end() && first->location==at+8 &&
                           first->signature==prefixSignature(part))skin=material;
                    }
                    if(pass && material==champions::none && kind==1)material=skin;
                    const auto tail=at+part.tailOffset+8;
                    auto last=std::lower_bound(bank.segments.begin(),bank.segments.end(),tail,
                        [](const auto& s,Key addr){return s.location<addr;});
                    if(last==bank.segments.end() || last->location!=tail ||
                       last->signature!=part.tailSignature)continue;
                }
                Entry e{part,{}};
                e.material=material;
                e.exactEquipment=!pass && kind==2 && part.variant;
                if(!fromLibrary(bank,at,kind,e)){
                    e.pieces.clear();
                    Byte header[64];
                    bank.disc.clear();
                    if(!bank.disc.seekg(at) || !bank.disc.read(reinterpret_cast<char*>(header),64) ||
                       !matchesPrefix(part,header))continue;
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
        if(!data.validPalette(pose))return false;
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
    using Graph=engine::render::Scene;
    using Vertex=champions::display::Influence;
    static bool tracing(){
        static const bool enabled=os::env("RTA_LIFECYCLE")=="1";
        return enabled;
    }
    Graph graph;
    Graph::Registry handles;
    using Rig=champions::display::Rig;
    using Handle=engine::render::Handle;
    std::shared_ptr<Rig> evaluate(const bridge::Models& data,unsigned index,unsigned frame){
        const auto& p=data.pose[index];
        if(!data.validPalette(p))return {};
        auto id=data.identity[index];
        auto* cache=id && p.count?&palettes[id]:nullptr;
        if(cache && cache->result && cache->joints.size()==p.count &&
           !std::memcmp(cache->base.data(),p.base,sizeof p.base) &&
           !std::memcmp(cache->joints.data(),data.joint+p.first,p.count*sizeof(*data.joint))){
            cache->frame=frame;
            return cache->result;
        }
        auto rig=std::make_shared<Rig>();
        if(!palette(rig->bones,data,index))return {};
        rig->count=p.count?p.count:64;
        if(cache){
            std::copy_n(p.base,16,cache->base.begin());
            cache->joints.assign(data.joint+p.first,data.joint+p.first+p.count);
            cache->result=rig;
            cache->frame=frame;
        }
        return rig;
    }
    struct Prepared {
        std::array<std::shared_ptr<Rig>,256> poses{};
        std::shared_ptr<const Graph::Snapshot<Vertex>> snapshot;
        std::array<unsigned,257> offsets{};
    };
    Prepared prepare(const bridge::Models& data,unsigned frame){
        Prepared result;
        if(mesh::terrainPass!="native-only")return result;
        const bool trace=tracing();
        if(trace)graph.observer=[](Graph::Event event){
            constexpr const char* names[]={"spawn","hidden","shown","despawn"};
            std::fprintf(stderr,"[graph-life] event=%s generation=%llu parent=%llu\n",
                names[unsigned(event.change)],(unsigned long long)event.entity.generation,
                (unsigned long long)event.parent.generation);
        };
        const auto count=std::min(data.poses,256u);
        std::array<Key,256> visible{};
        std::copy_n(data.identity,count,visible.begin());
        std::sort(visible.begin(),visible.begin()+count);
        graph.reconcile(handles,data.liveIdentities,{visible.data(),count});
        auto root=[&](Key id){return graph.acquire(handles,id);};
        using Kind=champions::EntityKind;
        std::array<Handle,256> actors{};
        std::vector<Graph::Binding> bindings;
        for(unsigned i=0;i<count;++i){
            auto kind=data.entity[i].kind;
            if(data.entity[i].transient()){
                auto id=data.identity[i];
                if(id && std::binary_search(data.liveIdentities.begin(),data.liveIdentities.end(),id))
                    root(id); // A cold first draw still owns its lifetime.
                continue;
            }
            if(kind!=Kind::player && kind!=Kind::actor && kind!=Kind::npc &&
               kind!=Kind::enemy && kind!=Kind::preview)continue;
            auto id=data.identity[i];
            if(!id || !data.pose[i].count || !data.validPalette(data.pose[i]) ||
               !std::binary_search(data.liveIdentities.begin(),data.liveIdentities.end(),id))continue;
            auto h=root(id);
            auto pose=evaluate(data,i,frame);
            if(!pose || !graph.evaluate(h,pose))continue;
            result.poses[i]=pose;
            actors[i]=h;
            bindings.clear();
            for(unsigned j=i+1;j<count;++j){
                auto& e=data.entity[j];
                if(e.kind==Kind::equipment && e.parent==i)
                    bindings.push_back({e.gripSlot,e.gripAsset});
            }
            // Duplicate or unidentified grips cannot safely replace a child.
            if(!graph.sync(h,bindings))continue;
            for(unsigned j=i+1;j<count;++j){
                auto& e=data.entity[j];
                if(e.kind!=Kind::equipment || e.parent!=i || e.owner!=id ||
                   data.pose[j].count || !e.socket.valid(pose->count))continue;
                auto child=graph.child(h,e.gripSlot);
                auto grip=evaluate(data,j,frame);
                if(grip && graph.evaluate(child,grip)){
                    result.poses[j]=grip;
                    actors[j]=child;
                }
            }
        }
        std::vector<Graph::Submission<Vertex>> submissions;
        const auto parts=std::min(data.parts,256u);
        for(unsigned i=0;i<parts;++i){
            result.offsets[i]=unsigned(submissions.size());
            auto& part=data.part[i];
            if(part.pose>=data.poses || part.pose>=std::size(data.pose))continue;
            auto& item=data.entity[part.pose];
            auto id=data.identity[part.pose];
            auto handle=actors[part.pose];
            bool animated=graph.valid(handle);
            if(item.transient() && (!handles.contains(id) || !data.validPalette(data.pose[part.pose])))continue;
            if(!animated && (!id || !item.placed || (!item.rigidScenery && !item.transient()) ||
                             data.pose[part.pose].count))continue;
            // Only committed, validated bindings enter the immutable list.
            // The first draw still resolves the archive and strip material.
            auto entry=cached(part,partKey(part));
            if(!entry || entry->pieces.size()>8192-submissions.size())continue;
            bool projected=item.transient() && !item.rigidScenery;
            if(animated){
                if(item.kind==Kind::equipment && (!entry->exactEquipment || part.variant!=item.gripAsset))continue;
            }else{
                handle=root(id);
                auto matrix=item.placement;
                if(projected)std::copy_n(data.pose[part.pose].base,16,matrix.begin());
                if(!graph.transform(handle,matrix))continue;
            }
            if(animated && !unsigned(part.variant) && (item.kind==Kind::npc || item.kind==Kind::actor))
                checkNormals(*entry);
            auto start=submissions.size();
            for(auto& piece:entry->pieces){
                if(!piece.mesh || !piece.mesh->identity || piece.source==champions::none){
                    submissions.resize(start);break;
                }
                if(animated && piece.mesh->requiredJoints>result.poses[part.pose]->count){
                    submissions.resize(start);break;
                }
                submissions.push_back({handle,piece.mesh,piece.source,projected});
            }
        }
        if(trace)for(unsigned i=0;i<count;++i)if(graph.valid(actors[i]) && data.identity[i] && frame%100==0)
            std::fprintf(stderr,"[actor-link] frame=%u id=%llu generation=%llu\n",frame,
                (unsigned long long)data.identity[i],(unsigned long long)actors[i].generation);
        result.offsets[parts]=unsigned(submissions.size());
        if(!submissions.empty())result.snapshot=graph.freeze<Vertex>(submissions,data.sceneryCamera);
        return result;
    }
    template<class Emit> void draw(Bank& bank,const bridge::Models& data,Emit emit,unsigned frame,bool stats){
        std::erase_if(palettes,[&](auto& it){return frame-it.second.frame>1;});
        auto prepared=prepare(data,frame);
        unsigned shared=0,cold=0,skinned=0,grips=0,ordinary=0;
        unsigned bound=0,issued=0,attempts=0,last=~0u;
        const bool sample=stats && frame%100==0;
        std::vector<std::pair<unsigned,std::uint64_t>> bindings;
        unsigned projectedSlots=0,assembled=0,triangles=0;
        // Every resident strip fills every active clip and normal before
        // assembly. Depth-only draws leave XY at the initial zero for this
        // entire call. Keep decoder scratch isolated on a cache miss.
        Draw draw{};
        std::shared_ptr<champions::display::Rig> rig;
        bool animated=false;
        for(unsigned i=0;i<data.parts && i<256 && attempts<8192;i++){
            auto& part=data.part[i];
            if(part.pose!=last){
                last=~0u;
                if(part.pose>=data.poses || part.pose>=std::size(data.pose))continue;
                const auto& p=data.pose[part.pose];
                if(!data.validPalette(p))continue;
                rig=prepared.poses[part.pose];
                if(!rig && prepared.snapshot && prepared.offsets[i]<prepared.offsets[i+1]){
                    auto& matrix=prepared.snapshot->draws[prepared.offsets[i]].clip;
                    rig=std::make_shared<Rig>();
                    // Rigid snapshots deliberately alias every authored joint.
                    rig->count=std::size(rig->bones);
                    for(auto& bone:rig->bones)std::copy(matrix.begin(),matrix.end(),bone);
                }
                if(!rig)rig=evaluate(data,part.pose,frame);
                if(!rig)continue;
                animated=false;
                if(part.castSeat && part.castSeat<=4 && art::clips[part.castSeat-1].anim.load() &&
                   art::now()-art::clips[part.castSeat-1].start.load()<=60){
                    auto modified=std::make_shared<Rig>(*rig);
                    animated=art::animate(*modified,part.castSeat-1);
                    if(animated)rig=modified;
                }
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
            if(auto a=art::byId(part.artModel);a && a->b[0]>=3 && a->b[0]<=6){
                // A replacement mesh uses the same evaluated socket or skeletal palette.
                // Split triangle lists at whole triangles for the 83-corner actor stream.
                for(unsigned start=40;start<a->b.size() && ++attempts<=8192;start+=81*24){
                    ResidentBatch batch{};
                    batch.kind=2;batch.stride=3;batch.owner=data.owner(part.pose);
                    batch.artModel=a->id;batch.artTexture=part.artTexture;
                    batch.geometry=(uint64_t(a->id)<<32)|start;
                    batch.previewLight=data.entity[last].previewLight;
                    batch.statusLight=data.entity[last].statusLight;
                    batch.count=std::min(81u,unsigned(a->b.size()-start)/24);
                    Draw projected{};projected.kind=2;projected.projected.slots=batch.count;
                    bool authored[81]{};
                    for(unsigned j=0;j<batch.count;j++){
                        unsigned off=start+(j%6>=3 && j%3<2?(j%3?j-1:j+1):j)*24;
                        auto& c=batch.corners[j];
                        c.restart=j%3!=2;
                        float v[3],normal[3];
                        for(unsigned k=0;k<3;k++){
                            v[k]=a->f(off+4*k)*a->f(4);
                            normal[k]=std::int8_t(a->b[off+21+k]);
                        }
                        for(unsigned k=0;k<3;k++){
                            float angle=a->f(20+4*k)*.01745329252f;
                            float& x=v[(k+1)%3];float& y=v[(k+2)%3];
                            float prev=x;
                            x=x*std::cos(angle)-y*std::sin(angle);
                            y=prev*std::sin(angle)+y*std::cos(angle);
                            float& nx=normal[(k+1)%3];float& ny=normal[(k+2)%3];
                            prev=nx;
                            nx=nx*std::cos(angle)-ny*std::sin(angle);
                            ny=prev*std::sin(angle)+ny*std::cos(angle);
                        }
                        unsigned joint=a->b[off+20];
                        auto m=rig->bones[joint<rig->count?joint:0];
                        for(unsigned k=0;k<4;k++){
                            float value=m[12+k];
                            for(unsigned l=0;l<3;l++)value+=m[4*l+k]*(v[l]+a->f(8+4*l));
                            projected.projected.clip[j][k]=value;
                            c.clip[k]=k==2?value*0x1p-46f:value;
                        }
                        auto uv=[](float x){return unsigned((x==1.f?1.f:x-std::floor(x))*16383.f);};
                        c.u=uv(a->f(off+12));c.v=uv(a->f(off+16));c.normal[2]=127;
                        if(normal[0] || normal[1] || normal[2]){
                            // Same scale removal and camera W axis as rta_mesh.hpp.
                            auto axis=[&](unsigned k){
                                float x=m[k],y=m[4+k],z=m[8+k];
                                float scale=std::sqrt(x*x+y*y+z*z);
                                return scale>0?(normal[0]*x+normal[1]*y+normal[2]*z)/scale:0.f;
                            };
                            auto n=champions::Vec{axis(0),axis(1),axis(3)}.unit();
                            if(n.finite() && n.dot(n)>.5f){
                                c.normal[0]=std::int8_t(n.x*127);c.normal[1]=std::int8_t(n.y*127);c.normal[2]=std::int8_t(n.z*127);
                                authored[j]=true;
                            }
                        }
                    }
                    if(!projected.projectStrip(true))continue;
                    for(unsigned j=0;j<batch.count;j+=3){
                        if(authored[j] && authored[j+1] && authored[j+2])continue;
                        auto point=[&](unsigned i){
                            auto v=batch.corners[i].clip;
                            return champions::Vec{v[0],v[1],v[3]};
                        };
                        auto p=point(j);
                        auto n=(point(j+1)-p).cross(point(j+2)-p).unit();
                        if(!n.finite())continue;
                        if(j%6)n=n*-1.f;
                        for(unsigned k=j;k<j+3;k++){
                            if(authored[k])continue;
                            auto normal=batch.corners[k].normal;
                            normal[0]=std::int8_t(n.x*127);normal[1]=std::int8_t(n.y*127);normal[2]=std::int8_t(n.z*127);
                        }
                    }
                    for(unsigned j=0;j<batch.count;j++){
                        auto& c=batch.corners[j];
                        c.x=projected.coords[j][0];c.y=projected.coords[j][1];c.z=projected.coords[j][2];
                    }
                    if constexpr(std::is_same_v<Emit,std::vector<ResidentBatch>*>)emit->push_back(batch);
                    else emit(batch);
                    ++issued;
                }
                continue;
            }
            unsigned cursor=prepared.offsets[i];
            unsigned transientDraws=0;
            for(auto& piece:entry->pieces){
                if(++attempts>8192)break;
                auto& strip=piece.strip;
                const auto* packet=prepared.snapshot && cursor<prepared.offsets[i+1]?
                    &prepared.snapshot->draws[cursor++]:nullptr;
                // A cache reset between preparation and use may have
                // replaced an entry. Never mix two binding generations.
                if(animated)packet=nullptr;
                if(packet && (packet->mesh!=piece.mesh || packet->material!=piece.source))packet=nullptr;
                const bool native=mesh::terrainPass=="native-only";
                std::shared_ptr<champions::display::Geometry> imported;
                if(native && piece.mesh){
                    if(piece.mesh->points.size()!=strip.slots || strip.slots>std::size(draw.normals))continue;
                    if(sample){
                        projectedSlots+=strip.slots;
                        bindings.emplace_back(last,piece.mesh->identity);
                    }
                    draw.kind=strip.kind;
                    draw.stride=strip.program==0x220?4:3;
                    draw.projected.slots=strip.slots;
                    draw.projected.key=piece.key;
                    if(packet){
                        if(!packet->project([&](unsigned j,auto clip,auto normal){
                            draw.projected.clip[j]=clip;
                            draw.normals[j]=normal;
                        }))draw.kind=0;
                    }else for(unsigned j=0;j<strip.slots;j++)
                        if(!piece.mesh->points[j].project(rig->bones,draw.projected.clip[j],draw.normals[j])){
                            draw.kind=0;break;
                        }
                }else{
                    draw=Draw{};
                    if(native){
                        imported=std::make_shared<champions::display::Geometry>();
                        imported->points.resize(84);
                    }
                    draw.bind(strip,reinterpret_cast<const Byte*>(rig->bones),256,piece.count,strip.program,
                              nullptr,nullptr,imported?imported->points.data():nullptr);
                }
                // The direct renderer keeps the strips through lighting and
                // colour submission. Build into that storage once. Immediate
                // callers still consume a single local strip.
                constexpr bool retained=std::is_same_v<Emit,std::vector<ResidentBatch>*>;
                auto allocate=[&]() -> decltype(auto) {
                    if constexpr(retained)return emit->emplace_back();
                    else return ResidentBatch{};
                };
                auto&& batch=allocate();
                const bool rigid=native && data.entity[last].rigidScenery && !data.pose[last].count;
                const auto& entity=data.entity[last];
                const bool attached=native && entry->exactEquipment && !data.pose[last].count &&
                    entity.kind==champions::EntityKind::equipment && entity.parent<last &&
                    entity.socket.valid(data.pose[entity.parent].count);
                if(draw.kind && draw.projectStrip(true,retained && mesh::nativeFrame) && batch.assemble(strip,draw,piece.count,bank,piece.mesh.get(),
                        packet?packet->material:(rigid || attached)?piece.source:champions::none,&piece.topology)){
                    if(sample){
                        ++assembled;
                        for(unsigned j=2;j<batch.count;j++)triangles+=!batch.corners[j].restart;
                    }
                    if(packet && packet->pose){
                        if(packet->parent==Handle{})++skinned;
                        else ++grips;
                    }else if(packet)++shared;
                    else if(prepared.poses[last])++ordinary;
                    else if(entity.placed)++cold;
                    if(packet && entity.transient())++transientDraws;
                    if(rigid || attached || prepared.poses[last] || (native && entity.transient()))
                        piece.source=batch.material;
                    if(entry->material!=champions::none)batch.material=entry->material;
                    // Body sheets use alpha for highlights. A hair or armour
                    // part may share the pose, but also carries a model key.
                    auto kind=data.entity[part.pose].kind;
                    // The original enemy body pass tests alpha LESS than 0x7f.
                    // Only interpret a confirmed resident archive pair this way.
                    // The unskinned 0x210 foliage pass uses the same low-alpha
                    // test. Only masked sheets participate in the GPU cutout.
                    batch.inverseCoverage=native && (strip.program==0x210 ||
                        (kind==champions::EntityKind::enemy && entry->material!=champions::none && (part.variant>>32)));
                    batch.opaqueSkin=native && part.variant && !unsigned(part.variant) &&
                        (kind==champions::EntityKind::player || kind==champions::EntityKind::preview);
                    // A four-word skin vertex describes animation, not gloss.
                    // Preserve separately bound hair, armour and socket materials.
                    batch.bodySheet=native && !unsigned(part.variant) &&
                        (kind==champions::EntityKind::npc || kind==champions::EntityKind::actor ||
                         kind==champions::EntityKind::player || kind==champions::EntityKind::preview ||
                         kind==champions::EntityKind::enemy);
                    if(imported){
                        imported->points.resize(batch.count);
                        for(unsigned j=2;j<batch.count;j++)if(!batch.corners[j].restart)
                            imported->indices.insert(imported->indices.end(),{j-2+(j&1),j-1-(j&1),j});
                        if(!finishMesh(*imported,strip) || !piece.topology.prepare(*imported)){
                            if constexpr(retained)emit->pop_back();
                            continue;
                        }
                        piece.mesh=imported;
                        piece.key=batch.key;
                    }
                    batch.artTexture=part.artTexture;
                    batch.owner=data.owner(part.pose);
                    batch.previewLight=entity.previewLight;
                    batch.sampleCrystal=entity.sampleCrystal;
                    batch.pedestal=entity.pedestal;
                    batch.lightOrigin=entity.lightOrigin;
                    batch.statusLight=entity.statusLight;
                    batch.rigidScenery=rigid && !batch.sky && piece.mesh && piece.mesh->identity;
                    batch.geometry=batch.rigidScenery?piece.mesh->identity:strip.location;
                    if(attached && !batch.sky && piece.mesh && piece.mesh->identity){
                        batch.socketJoint=entity.socket.joint;
                        // Keep matching meshes on different hands distinct during interpolation.
                        engine::render::ContentKey key{piece.mesh->identity};
                        key.add(entity.socket.joint);
                        for(float v:entity.socket.local)key.scalar(v);
                        batch.geometry=key.value;
                    }
                    if(native && !batch.sky)batch.instance={piece.mesh,packet && packet->pose?packet->pose:rig};
                    if constexpr(!retained)emit(batch);
                    ++issued;
                }else{
                    if constexpr(retained)emit->pop_back();
                    if(!stats || frame%100!=0)continue;
                    std::fprintf(stderr,"[model-miss] part=%u pose=%u bones=%u kind=%u program=%x slots=%u key=%llx\n",
                        i,last,data.pose[last].count,draw.kind,strip.program,strip.slots,
                        static_cast<unsigned long long>(strip.location));
                }
            }
            if(data.entity[last].transient() && frame%5==0 && tracing()){
                auto id=data.identity[last];
                auto it=handles.find(id);
                auto generation=it==handles.end()?0:it->second.generation;
                std::fprintf(stderr,"[transient-draw] frame=%u id=%llu generation=%llu shared=%u pieces=%zu\n",
                    frame,(unsigned long long)id,(unsigned long long)generation,transientDraws,entry->pieces.size());
            }
        }
        if(sample){
            std::sort(bindings.begin(),bindings.end());
            const auto distinct=std::unique(bindings.begin(),bindings.end())-bindings.begin();
            std::fprintf(stderr,"[strips] frame=%u slots=%u bindings=%zu repeated=%zu assembled=%u vertices=%u\n",
                         frame,projectedSlots,bindings.size(),bindings.size()-distinct,assembled,triangles*3);
        }
        if(stats && frame%100==0 && (skinned || grips || ordinary))
            std::fprintf(stderr,"[shared-actors] frame=%u skinned=%u grips=%u fallback=%u\n",frame,skinned,grips,ordinary);
        if(stats && frame%100==0 && (shared || cold))
            std::fprintf(stderr,"[shared-scene] frame=%u draws=%u fallback=%u live=%zu\n",frame,shared,cold,handles.size());
        if(stats && (bound!=data.parts || data.rejected || issued!=attempts || frame%10==0))
            std::fprintf(stderr,"[models] frame=%u poses=%u joints=%u parts=%u/%u rejected=%u batches=%u/%u\n",
                frame,data.poses,data.joints,bound,data.parts,data.rejected,issued,attempts);
    }
};
}
