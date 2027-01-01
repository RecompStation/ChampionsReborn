#pragma once
#include "ps2/rta_mesh.hpp"
#include "engine/preview.hpp"
#include <fstream>
#include "champions/content.hpp"
#include <unordered_map>
#include <vector>

namespace ps2::live {
using namespace mesh;
using Byte=unsigned char;
using Key=std::uint64_t;
template<class T> inline T load(const Byte *p){
    T value;
    std::memcpy(&value,p,sizeof value);
    return value;
}
struct Strip {
    Quad data[128]{};
    Key location=0;
    unsigned seams=0;
    unsigned program=0;
    unsigned kind=0,slots=0;
    std::uint16_t uv[84][2]{};
    bool unpack(const Byte *p,unsigned size,unsigned n){
        if(n<3 || n>41)return false;
        unsigned normals=(6*n+3)&~3u;
        if(size<normals+8)return false;
        if(load<unsigned>(p+normals)==0x05000000)normals+=4;
        unsigned scatter=normals+4+((3*n+3)&~3u);
        if(size<scatter+4+6*(n+2) || p[normals+3]!=106 || p[normals+2]!=n ||
           p[scatter+3]!=105 || p[scatter+2]!=n+2)return false;
        for(unsigned i=0;i<n+2;++i)for(unsigned j=0;j<3;++j){
            auto k=i*3+j;
            if(i<n){
                data[i][j]=unsigned(load<std::int16_t>(p+k*2));
                data[n+i][j]=unsigned(load<std::int8_t>(p+normals+4+k));
            }
            data[2*n+i][j]=load<std::uint16_t>(p+scatter+4+2*k);
        }
        // Rebuild the remainder of the double buffer from this same strip.
        // 0x6e carries joint influences, 0x6d carries seam copies and
        // 0x6c supplies one or two material headers. Check each destination.
        unsigned at=scatter+4+((6*(n+2)+3)&~3u),next=3*n+2;
        for(unsigned part=0;part<5 && at+4<=size;++part){
            unsigned op=p[at+3],count=p[at+2],dest=p[at];
            if(!count || p[at+1]!=0xc0 || dest!=next || count>128-next)return false;
            unsigned unit=op==110?1:op==109?2:op==108?4:0;
            at+=4;
            if(!unit || size-at<unit*4*count)return false;
            for(unsigned i=0;i<count;++i)for(unsigned j=0;j<4;++j){
                auto value=p+at+unit*(i*4+j);
                data[next+i][j]=unit==1?*value:unit==2?load<std::uint16_t>(value):load<unsigned>(value);
            }
            at+=unit*4*count;
            next+=count;
            if(op==109)seams=dest;
            if(op==108){
                // Specular pickups carry another packed normal set for
                // the second material. Native lighting uses the first.
                if(at+4<=size && p[at+3]==106){
                    if(p[at]!=next || p[at+1]!=128 || p[at+2]!=n || n>128-next)return false;
                    at+=4+((3*n+3)&~3u);
                }
                if(at+12>size || p[at+3]!=20 || p[at+7]!=1 || p[at+11]!=101)return false;
                program=load<std::uint16_t>(p+at)*8u;
                slots=p[at+10];
                if(slots<3 || slots>83 || (data[dest][0]&32767)!=slots || at+12+slots*4>size)return false;
                std::memcpy(uv,p+at+12,slots*4);
                return true;
            }
        }
        return false;
    }
    bool matches(const Byte *input,unsigned n,bool world)const{
        auto shift=read(input,0);
        for(unsigned j=0;j<3;++j)shift[j]-=data[0][j];
        for(unsigned i=0;i<3*n+2;++i){
            auto value=read(input,i);
            for(unsigned j=0;j<3;++j)
                if(value[j]!=data[i][j]+(world && i<n?shift[j]:0))return false;
        }
        return true;
    }
};

// Read only from this launch's local disc. The index is a hint, never an
// authority on geometry. Cache immutable local coordinates, never game state.
struct Bank {
    std::ifstream disc;
    char digest[32]{};
    champions::content::Library library;
    std::unordered_map<Key,unsigned> dimensions;
    struct Segment { Key location; unsigned signature,count; };
    std::vector<Segment> segments;
    void loadMetadata(){
        namespace db=champions::content;
        db::Blob b;
        if(library.read(db::materials,b) && b.bytes.size()%12==0){
            Key at;unsigned dims;
            while(b.get(at) && b.get(dims))dimensions.emplace(at,dims);
        }
        if(library.read(db::parts,b) && b.bytes.size()%16==0){
            Segment s{};
            while(b.get(s.location) && b.get(s.signature) && b.get(s.count)){
                if(s.location<8 || s.location>=(1ull<<35) || s.count<3 || s.count>41 ||
                   (!segments.empty() && s.location<=segments.back().location)){segments.clear();break;}
                segments.push_back(s);
            }
        }
    }
    unsigned extent(Key at){
        if(auto it=dimensions.find(at);it!=dimensions.end())return it->second;
        disc.clear();
        unsigned dims=0;
        if(!disc.seekg(at)||!disc.read(reinterpret_cast<char*>(&dims),4))return 0;
        dimensions.emplace(at,dims);
        return dims;
    }
    std::vector<std::array<Byte,20>> records;
    std::unordered_map<Key,Strip> cache;
    // A mesh can be placed many times with different materials. Match
    // both the strip extent and the untranslated STROW origin.
    using Placement=std::array<Byte,132>;
    std::vector<Placement> placements;
    using Gear=std::array<Byte,36>;
    std::vector<Gear> gear;
    std::unordered_map<Key,champions::assets::Texture> textures;
    std::vector<Byte> bytes;
    Key previousBank=~Key{};
    unsigned pixels=0;
    unsigned placement(const Strip& strip,const Byte* input)const{
        if(strip.kind!=3 || placements.empty())return 0;
        auto q=read(input,0);
        auto it=std::upper_bound(placements.begin(),placements.end(),strip.location,
            [](Key key,const Placement& item){return key<load<Key>(item.data());});
        unsigned found=0;
        for(unsigned i=0;i<256 && it!=placements.begin();++i){
            const auto* p=(--it)->data();
            if(load<Key>(p+8)<=strip.location)break;
            bool match=true;
            for(unsigned j=0;j<3;++j)match&=(load<unsigned>(p+28+4*j)==q[j]-strip.data[0][j]);
            if(!match)continue;
            if(found)return 0;
            found=unsigned(it-placements.begin())+1;
        }
        return found;
    }
    unsigned tint(unsigned id,const Strip& strip){
        auto p=placements[id-1].data();
        auto at=load<Key>(p+16);
        unsigned size=load<unsigned>(p+24),entry=load<unsigned>(p+40);
        if(!size || size>(8u<<20) || entry>=size || at>=(Key(1)<<35))return 0;
        if(pixels>=(4u<<20) || textures.size()>=1024){textures.clear();pixels=0;}
        auto [it,fresh]=textures.try_emplace(at+entry);
        auto& tex=it->second;
        if(fresh){
            if(at!=previousBank || bytes.size()!=size){
                previousBank=~Key{};
                bytes.resize(size);
                disc.clear();
                if(!disc.seekg(at) || !disc.read(reinterpret_cast<char*>(bytes.data()),size))return 0;
                previousBank=at;
            }
            try{
                tex.terrain(bytes,entry);
                pixels+=unsigned(tex.rgba.size());
            }catch(const std::runtime_error&){tex={};}
            static const bool stats=os::env("RTA_ENGINE_STATS")=="1";
            if(stats && !tex.rgba.empty())std::fprintf(stderr,"[live-material] placement=%u size=%ux%u\n",id,tex.width,tex.height);
        }
        if(tex.rgba.empty())return 0;
        unsigned sum[3]{},n=0;
        auto image=tex.image();
        for(unsigned i=0;i<strip.slots;++i){
            auto color=image.sample((strip.uv[i][0]&16383)/(16.f*image.w),(strip.uv[i][1]&16383)/(16.f*image.h));
            if(!color[3])continue;
            for(unsigned j=0;j<3;++j)sum[j]+=color[j];
            ++n;
        }
        // Four bits per channel leave 20 bits for the placement identifier.
        unsigned packed=0;
        if(n)for(unsigned j=0;j<3;++j)packed|=(sum[j]/n>>4)<<(4*j);
        return packed;
    }
    bool attempted=false;
    void open(const std::string& dir,const std::string& iso,bool onlyPlacements=false,bool useLibrary=true){
        attempted=true;
        std::ifstream index(os::path(dir)/"native.idx",std::ios::binary);
        char header[40];
        unsigned count=0;
        if(!index.read(header,40) || std::memcmp(header,"RTAIDX11",8) ||
           !index.read(reinterpret_cast<char*>(&count),4) || !count || count>1000000)return;
        unsigned instances=0;
        if(!index.read(reinterpret_cast<char*>(&instances),4) || instances>1000000)return;
        unsigned items=0;
        if(!index.read(reinterpret_cast<char*>(&items),4) || items>65536)return;
        std::memcpy(digest,header+8,32);
        if(useLibrary && mesh::terrainPass=="native-only" && os::env("RTA_CONTENT")!="0"){
            if(library.open(os::path(dir)/"native.pack",digest))loadMetadata();
            if(os::env("RTA_ENGINE_STATS")=="1")std::fprintf(stderr,"[content] entries=%zu\n",library.entries.size());
        }
        disc.open(os::path(iso),std::ios::binary);
        if(!disc)return;
        if(onlyPlacements)index.seekg(count*20,std::ios::cur);
        else records.resize(count);
        if(!onlyPlacements && !index.read(reinterpret_cast<char*>(records.data()),count*20)){records.clear();return;}
        placements.resize(instances);
        if(!index.read(reinterpret_cast<char*>(placements.data()),instances*sizeof(Placement)))placements.clear();
        if(onlyPlacements || mesh::actorPass){
            gear.resize(items);
            if(!index.read(reinterpret_cast<char*>(gear.data()),items*sizeof(Gear)))gear.clear();
        }
    }
    const Strip *find(const Byte *input,unsigned n,bool world){
        if(n<3 || n>41 || records.empty())return nullptr;
        auto a=read(input,0),b=read(input,1);
        Key key=Key(n)<<48;
        for(unsigned j=0;j<3;++j)key|=Key((b[j]-a[j])&65535)<<(16*j);
        auto it=std::lower_bound(records.begin(),records.end(),key,
            [](const auto& record,Key value){return load<Key>(record.data())<value;});
        unsigned probes=0;
        for(;it!=records.end() && load<Key>(it->data())==key && probes<16;++it){
            auto at=load<Key>(it->data()+8);
            auto info=load<unsigned>(it->data()+16);
            unsigned size=info&0xffffff,kind=info>>24;
            if((kind==3)!=world || !kind || kind>3 || size>4096 || at>=(Key(1)<<35))continue;
            ++probes;
            if(cache.size()>=8192)cache.clear();
            auto [pos,fresh]=cache.try_emplace(at);
            auto &strip=pos->second;
            if(fresh){
                strip.location=at;
                Byte bytes[4096];
                disc.clear();
                if(disc.seekg(at) && disc.read(reinterpret_cast<char*>(bytes),size) &&
                   strip.unpack(bytes,size,n))strip.kind=kind;
            }
            if(strip.kind==kind && strip.matches(input,n,world))return &strip;
        }
        return nullptr;
    }
};

struct Draw {
    Batch projected{};
    Point normals[84]{};
    unsigned kind=0,stride=0,instance=0;
    bool independent=false;
    unsigned coords[84][3]{};
    std::uint16_t uv[84][2]{};
    void bind(const Strip& strip,const Byte *ram,unsigned top,unsigned n,unsigned program,const void *view,const Bank::Placement* place,champions::display::Influence* points=nullptr){
        alignas(16) Byte input[2048];
        if(program!=strip.program)return;
        std::memcpy(input,strip.data,sizeof input);
        bool world=program>=0x230;
        if(world){
            // Once the instance is known the disc supplies the entire translation.
            // Unresolved instances must also pass exact output validation below.
            unsigned translation[3];
            if(place){
                for(unsigned j=0;j<3;++j)translation[j]=load<unsigned>(place->data()+28+j*4);
            }else{
                auto base=read(ram,top);
                for(unsigned j=0;j<3;++j)translation[j]=base[j]-strip.data[0][j];
            }
            for(unsigned i=0;i<n;++i){
                auto q=strip.data[i];
                for(unsigned j=0;j<3;++j)q[j]+=translation[j];
                std::memcpy(input+i*16,q.data(),12);
            }
        }
        projected={};
        if(!decode(projected,world?static_cast<const Byte*>(view):ram,top,n,program,input,mesh::actorPass && !world?normals:nullptr,points))return;
        stride=(program==0x220 || program==0x240)?4:3;
        if(projected.slots && projected.slots!=strip.slots)return;
        projected.slots=strip.slots;
        std::memcpy(uv,strip.uv,sizeof uv);
        kind=strip.kind;
    }
    // The camera and the disc strip suffice for unambiguous fixed-point
    // positions. Preserve the reference path at rounding boundaries and
    // outside the supported coordinate range.
    bool projectStrip(bool homogeneous=false,bool depthOnly=false){
        independent=kind!=3 || instance!=0;
        for(unsigned i=0;i<projected.slots;++i){
            const auto& v=projected.clip[i];
            if(homogeneous){
                // The GPU clips each triangle in homogeneous space. Screen
                // coordinates are only auxiliary samples for light probes.
                for(unsigned j=0;j<4;j++)if(!std::isfinite(v[j]))return false;
                // Direct actor triangles use clip-space XY. Only depth
                // contributes to the auxiliary edge ordering.
                for(unsigned j=depthOnly?2:0;j<3;j++){
                    double q=v[3]>0?double(v[j])/v[3]:0;
                    coords[i][j]=unsigned(std::clamp(j==2?q*0x1p-46:32768.+16.*q,0.,65535.));
                }
                continue;
            }
            if(!(v[3]>0))return false;
            for(unsigned j=0;j<3;++j){
                float value=j==2?std::ldexp(v[j]/v[3],-42):32768.f+16.f*(v[j]/v[3]);
                if(!(value>=0 && value<(j==2?16777216.f:65536.f)))return false;
                coords[i][j]=unsigned(value);
                float margin=j==2?std::max(.015f,value*.000001f):.012f;
                float fraction=value-coords[i][j];
                if(fraction<margin || fraction>1-margin)independent=false;
            }
        }
        return true;
    }
    bool validate(const Byte *src,unsigned size){
        auto header=read(src,0);
        unsigned n=header[0]&32767;
        if(!kind || n!=projected.slots || n<3 || n>83 || size!=1+n*stride || (header[1]>>28)!=stride ||
           (stride==3 ? header[2]!=0x413 : (n>63 || (header[2]!=0x41f3 && header[2]!=0x413f))))return false;
        for(unsigned i=0;i<n;++i){
            auto tex=read(src,1+i*stride);
            for(unsigned j=0;j<2;++j)if((tex[j]&65535)!=uv[i][j])return false;
            if(independent)continue;
            auto q=read(src,(i+1)*stride);
            for(unsigned j=0;j<3;++j)if(coords[i][j]!=(q[j]&(j==2?0xffffff:65535)))return false;
        }
        return true;
    }
    // Consume only the material, colour, fog and strip controls from the
    // original submission. XYZ and primary UV can now be discarded.
    void emit(const Byte *src,Byte *out)const{
        std::memcpy(out,src,16);
        for(unsigned i=0;i<projected.slots;++i){
            unsigned start=16*(1+i*stride);
            auto tex=read(src,1+i*stride);
            for(unsigned j=0;j<2;++j)tex[j]=(tex[j]&0xffff0000)|uv[i][j];
            std::memcpy(out+start,tex.data(),16);
            std::memcpy(out+start+16,src+start+16,16*(stride-2));
            auto q=read(src,(i+1)*stride);
            for(unsigned j=0;j<3;++j)
                q[j]=(q[j]&(j==2?0xff000000:0xffff0000))|coords[i][j];
            std::memcpy(out+start+16*(stride-1),q.data(),16);
        }
    }
};
// A complete skinned strip for the render thread. No guest addresses,
// GIF registers or material state cross this boundary.
struct ActorBatch {
    unsigned artTexture{},artModel{};
    struct Corner { unsigned x,y,z; std::uint16_t u,v; bool restart; std::int8_t normal[3]; float clip[4];
        float texU(unsigned width)const{return (u&16383)/(16.f*width);}
        float texV(unsigned height)const{return (v&16383)/(16.f*height);}
    };
    unsigned ticket{},material{},kind{},count{},stride{},key{};
    std::uint64_t owner{},geometry{};
    bool rigidScenery{};
    bool sampleCrystal{},pedestal{};
    champions::Vec lightOrigin{};
    champions::Vec statusLight{};
    unsigned socketJoint=~0u;
    engine::render::PreviewLight previewLight{};
    bool sky{},opaqueSkin{},inverseCoverage{},bodySheet{};
    Corner corners[84]{};
    // Cull only when every vertex is outside the same homogeneous plane.
    // Offscreen casters remain available to the light and reflection maps.
    bool visible(float width,float height)const{
        unsigned common=31;
        for(unsigned i=0;i<count;i++){
            auto c=corners[i].clip;
            float x=width*c[3],y=height*c[3];
            common&=(c[0]<-x?1:0)|(c[0]>x?2:0)|(c[1]<-y?4:0)|(c[1]>y?8:0)|(c[3]<=0?16:0);
            if(!common)return true;
        }
        return false;
    }
    // The final index of each triangle identifies a non-restart corner.
    // Resident geometry is immutable. Cache only its strip connectivity.
    struct Topology {
        std::uint64_t identity{};
        bool restart[84]{};
        bool prepare(const champions::display::Geometry& mesh){
            identity=0;
            if(mesh.points.size()>std::size(restart))return false;
            std::fill_n(restart,mesh.points.size(),true);
            for(unsigned i=2;i<mesh.indices.size();i+=3){
                if(mesh.indices[i]>=mesh.points.size())return false;
                restart[mesh.indices[i]]=false;
            }
            identity=mesh.identity;
            return true;
        }
    };
    bool assemble(const Strip& strip,const Draw& pose,unsigned n,const Bank& files,
                  const champions::display::Geometry* geometry=nullptr,unsigned resolved=champions::none,
                  const Topology* topology=nullptr){
        if(!pose.kind || pose.kind>2 || n<3 || n>41 || (!geometry && !strip.seams) ||
           strip.seams>=128 || strip.slots<3 || strip.slots>83)return false;
        if(resolved==champions::none){
            auto it=std::upper_bound(files.gear.begin(),files.gear.end(),strip.location,
                [](Key at,const Bank::Gear& p){return at<load<Key>(p.data()+12);});
            if(it==files.gear.begin())return false;
            resolved=unsigned(it-files.gear.begin()-1);
        }
        if(resolved>=files.gear.size())return false;
        const auto* p=files.gear[resolved].data();
        if(strip.location-load<Key>(p+12)>=load<unsigned>(p+20) ||
           (load<Key>(p)==0)!=(pose.kind==1))return false;
        sky=pose.kind==1 && p[8]==1;
        material=resolved;
        count=strip.slots;kind=pose.kind;stride=pose.stride;key=pose.projected.key;
        auto write=[&](unsigned i){
            auto& v=corners[i];
            if(mesh::nativeFrame){
                const auto& clip=pose.projected.clip[i];
                for(unsigned k=0;k<4;k++){
                    if(!std::isfinite(clip[k]))return false;
                    // The disc stores reverse depth in bits 46..61. Its
                    // fixed-point XY conversion adds four fractional bits to
                    // the legacy samples, never to hardware clip coordinates.
                    v.clip[k]=k==2?clip[k]*0x1p-46f:clip[k];
                }
            }
            v.x=pose.coords[i][0];v.y=pose.coords[i][1];v.z=pose.coords[i][2];
            auto normal=pose.normals[i];
            auto unit=champions::Vec{normal[0],normal[1],normal[3]}.unit();
            if(!unit.finite())return false;
            v.normal[0]=std::int8_t(127*unit.x);
            v.normal[1]=std::int8_t(127*unit.y);
            v.normal[2]=std::int8_t(127*unit.z);
            v.u=strip.uv[i][0];v.v=strip.uv[i][1];
            return true;
        };
        if(geometry){
            if(geometry->points.size()!=count)return false;
            Topology temporary;
            if(!topology || !geometry->identity || topology->identity!=geometry->identity){
                if(!temporary.prepare(*geometry))return false;
                topology=&temporary;
            }
            for(unsigned i=0;i<count;++i){
                corners[i].restart=topology->restart[i];
                if(!write(i))return false;
            }
            return true;
        }
        unsigned seen[84]{};
        {
            auto place=[&](unsigned addr,unsigned index){
                unsigned slot=(addr&32767)/stride;
                if(slot>=count || !index)return false;
                seen[slot]=index;
                corners[slot].restart=(addr&32768)!=0;
                return true;
            };
            auto copy=[&](unsigned a,unsigned b){
                unsigned source=(a&32767)/stride;
                return a==b || (source<count && place(b,seen[source]));
            };
            for(unsigned i=0;i<n;++i)if(!place(strip.data[2*n+2+i][0],i+1))return false;
            for(unsigned i=0;i<n;++i){
                auto q=strip.data[2*n+2+i];
                if(!copy(q[1],q[2]))return false;
            }
            unsigned extra=strip.data[strip.seams][0];
            if(extra>=128-strip.seams)return false;
            for(unsigned i=0;i<extra;++i){
                auto q=strip.data[strip.seams+1+i];
                if(!copy(q[0],q[1]) || !copy(q[2],q[3]))return false;
            }
        }
        for(unsigned i=0;i<count;++i){
            if(!seen[i] || !write(i))return false;
            auto& v=corners[i];
            if(i>=2 && (seen[i]==seen[i-1] || seen[i]==seen[i-2] || seen[i-1]==seen[i-2]))v.restart=true;
        }
        return true;
    }
};
static_assert(std::is_trivially_copyable_v<ActorBatch>);
struct ResidentBatch : ActorBatch {champions::display::Instance instance;};
inline thread_local ActorBatch models[2];
inline thread_local unsigned sequence=0;
inline thread_local Bank bank;
inline thread_local Draw pending[2];
inline thread_local bool staticProgram[2]{};
inline bool enabledLive(){
    static const bool allowed=os::env("RTA_LIVE")!="0";
    return !mesh::nativeFrame && allowed && (visual::flags()&(visual::renderer|visual::enhanced));
}
inline void beginLive(const Byte *ram,unsigned top,unsigned n,unsigned program,const void *view,
                      const std::string& dir,const std::string& iso){
    if(top!=256 && top!=635)return;
    if(mesh::worldPass)staticProgram[top==256]=program==0x230 || program==0x240;
    auto &draw=pending[top==256];
    draw.kind=0;
    if(mesh::actorPass)models[top==256].ticket=0;
    bool nativeActor=!mesh::nativeFrame && mesh::actorPass && (program==0x210 || program==0x220) && (visual::flags()&visual::renderer);
    if((!nativeActor && !enabledLive()) || (program!=0x210 && program!=0x220 && program!=0x230 && program!=0x240))return;
    if(!bank.attempted)bank.open(dir,iso);
    if(auto strip=bank.find(ram+top*16,n,program>=0x230)){
        draw.instance=bank.placement(*strip,ram+top*16);
        draw.bind(*strip,ram,top,n,program,view,draw.instance?&bank.placements[draw.instance-1]:nullptr);
        if(draw.kind && !draw.projectStrip())draw.kind=0;
        if(nativeActor && draw.kind){
            auto& model=models[top==256];
            if(model.assemble(*strip,draw,n,bank)){
                if(++sequence>65535)sequence=1;
                model.ticket=sequence;
            }
        }
        if(draw.kind && draw.instance && mesh::replaceTerrain){
            auto offset=strip->location-load<Key>(bank.placements[draw.instance-1].data());
            if(!(offset&3) && offset<16384)draw.instance|=unsigned(offset/4)<<20;
        }else if(draw.kind && draw.instance && (visual::flags()&visual::reflections))
            draw.instance|=bank.tint(draw.instance,*strip)<<20;
    }
}
inline const Byte *submitStrip(const Byte *src,unsigned first,unsigned size){
    if(first!=384 && first!=763)return src;
    auto &draw=pending[first==763];
    alignas(16) static thread_local Byte packet[4096];
    if(enabledLive()){
        bool accepted=draw.validate(src,size);
        if(accepted)draw.emit(src,packet);
        static const bool stats=os::env("RTA_ENGINE_STATS")=="1";
        if(stats){
            static thread_local unsigned totals[4]{},count=0;
            static thread_local unsigned independent=0;
            if(accepted && draw.independent)++independent;
            ++totals[accepted?draw.kind:0];
            ++count;
            if((count&(count-1))==0)std::fprintf(stderr,
                "[live] model=%u equipment=%u world=%u hybrid=%u direct=%u\n",totals[1],totals[2],totals[3],totals[0],independent);
        }
        if(accepted){
            const auto* shaded=mesh::active()?mesh::packet(packet,first,size):packet;
            if(shaded!=packet)std::memcpy(packet,shaded,16*size);
            // PACKED RGBA uses only the low byte of each word. Transport
            // homogeneous X,Y,W through the ordered queue in the other 96 bits.
            auto header=read(packet,0);
            header[0]|=0x00800000;
            if(draw.kind==3)header[3]=draw.instance;
            std::memcpy(packet,header.data(),16);
            for(unsigned i=0;i<draw.projected.slots;++i){
                const auto& v=draw.projected.clip[i];
                auto* rgba=packet+16*((i+1)*draw.stride-1);
                float xyw[]={v[0],v[1],v[3]};
                for(unsigned j=0;j<4;++j)
                    std::memcpy(rgba+4*j+1,reinterpret_cast<const Byte*>(xyw)+3*j,3);
            }
            draw.kind=0;
            return packet;
        }
    }
    draw.kind=0;
    return mesh::active()?mesh::packet(src,first,size):src;
}
// Only signal which original packets to withhold. No placement, texture
// or geometry from this packet is used to construct the native draw list.
inline const Byte *submit(const Byte *src,unsigned first,unsigned size){
    auto result=submitStrip(src,first,size);
    if(!mesh::worldPass || (first!=384 && first!=763) || !size || size>256)return result;
    bool terrain=staticProgram[first==763];
    staticProgram[first==763]=false;
    if(!terrain){
        if(!mesh::actorPass)return result;
        auto& model=models[first==763];
        auto ticket=model.ticket;model.ticket=0;
        if(!ticket || size!=1+model.count*model.stride)return result;
        auto q=read(result,0);
        if((q[0]&32767)!=model.count || (q[1]>>28)!=model.stride ||
           (model.stride==3?q[2]!=0x413:(q[2]!=0x41f3 && q[2]!=0x413f)))return result;
        alignas(16) static thread_local Byte marked[4096];
        std::memcpy(marked,result,size*16);
        q[0]|=0x08000000;
        // NREG <= 4 leaves the upper four descriptors unused. Keep the
        // prior clip and mesh keys intact for an unclaimed draw.
        q[2]|=ticket<<16;
        std::memcpy(marked,q.data(),16);
        return marked;
    }
    auto header=read(result,0);
    unsigned n=header[0]&32767,stride=header[1]>>28;
    if(n<3 || size!=1+n*stride || (stride!=3 && stride!=4))return result;
    alignas(16) static thread_local Byte tagged[4096];
    std::memcpy(tagged,result,16*size);
    tagged[3]|=0x20; // reserved GIF tag bit 29
    return tagged;
}
}
