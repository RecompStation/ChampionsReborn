#pragma once
#include "ps2/rta_visual.hpp"
#include "champions/instances.hpp"
#include <array>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace ps2::mesh {
// RTA's MSCAL 0x44 consumes one half of VU1's double buffer and
// writes the strip after the other half. Do not share these across threads.
inline bool enabled(){return visual::flags()&(visual::meshes|visual::animation|visual::reflections|visual::dynamic);}
inline thread_local unsigned drawing=0,stripSlot=0;
inline thread_local bool carryingClip=false;
inline thread_local unsigned placement=0;
// Developer-only terrain handoff. The upper 12 bits carry a word offset
// instead of a reflection tint when both ends opt into this packet format.
// Read the launch mask directly here. The terrain packet format is chosen
// during static initialization, before other translation units may be ready.
inline const auto terrainPass=(visual::initial()&visual::nativeMode) ? std::string("native-only") :
    os::env("CHAMPIONS_DEV_ORIGINAL")=="1" ? std::string{} : os::env("RTA_TERRAIN_PASS");
inline const bool replaceTerrain=terrainPass=="1" || terrainPass=="omit";
inline const bool nativeFrame=terrainPass=="native" || terrainPass=="native-only";
inline const bool isolateActors=nativeFrame || terrainPass=="actors-only";
inline const bool actorPass=isolateActors || terrainPass=="actors" || terrainPass=="actors-omit";
inline thread_local unsigned actorTicket=0;
inline const bool worldPass=actorPass || terrainPass=="world" || terrainPass=="world-omit";
inline thread_local bool staticPacket=false;
inline thread_local unsigned terrainStrip=0;
inline thread_local bool terrainTaken=false;
using Quad=std::array<unsigned,4>;
using Point=std::array<float,4>;
struct Batch {
    Point clip[84]{};
    unsigned light[84]{};
    unsigned slots=0;
    unsigned key=0;
    bool ready=false;
};
inline thread_local Batch buffers[2];
constexpr unsigned tag=0x524d0000u;
inline Quad read(const unsigned char* p,unsigned pos){
    Quad q;
    std::memcpy(q.data(),p+16*pos,16);
    return q;
}

// Skin in homogeneous coordinates. The original animation evaluator has
// already composed the joint palettes with the current view and projection.
inline bool decode(Batch &batch,const unsigned char *ram,unsigned top,unsigned count,unsigned program=0x220,const unsigned char *source=nullptr,Point* normals=nullptr,champions::display::Influence* sourcePoints=nullptr){
    const bool world=program!=0x220;
    const bool terrain=program==0x230 || program==0x240;
    const unsigned stride=world && program!=0x240?3:4,limit=stride==3?84:63;
    if(count==0 || count>41 || (top!=256 && top!=635))return false;
    const auto *in=source?source:ram+16*top;
    unsigned at=count*3+2,run=0,bone=0;
    unsigned key=2166136261u;
    for(unsigned i=0;i<count;++i){
        auto p=read(in,i);
        Point xyz{};
        for(unsigned j=0;j<3;++j){
            int value=std::bit_cast<int>(p[j]);
            if(value<-32768 || value>32767)return false;
            xyz[j]=value/16.f;
            key=(key^(p[j]&255))*16777619u;
            key=(key^((p[j]>>8)&255))*16777619u;
        }
        xyz[3]=1.f;
        Point clip{},direction{};
        const auto normal=std::bit_cast<std::array<int,4>>(read(in,count+i));
        if(world)for(int j=0;j<3;++j)if(normal[j]<-128 || normal[j]>127)return false;
        champions::animation::Skin skin;
        champions::display::Influence vertex{xyz,0,0,{float(normal[0]),float(normal[1]),float(normal[2])}};
        unsigned shift=0;
        unsigned total=0;
        auto add=[&](unsigned joint,unsigned weight){
            if(joint>252 || joint%4 || weight>255)return false;
            if(sourcePoints){
                if(shift>=32)return false;
                vertex.joints|=(joint/4)<<shift;
                vertex.weights|=weight<<shift;
                shift+=8;
            }
            if(!world){
                if(!skin.add(joint/4,weight))return false;
                if(!normals){total+=weight;return true;}
            }
            // Remove projection scale from the palette before rotating
            // normals. The third camera axis is in W, not packed depth.
            Point axis{},scale{};
            for(unsigned j=0;j<4;++j){
                const auto row=std::bit_cast<Point>(read(ram,joint+j));
                const float factor=xyz[j]*float(weight);
                for(unsigned k=0;k<4;++k){
                    if(world)clip[k]+=row[k]*factor;
                    if(j<3 && k!=2){
                        axis[k]+=float(normal[j])*row[k];
                        scale[k]+=row[k]*row[k];
                    }
                }
            }
            for(int k:{0,1,3}){
                if(!(scale[k]>0))return false;
                direction[k]+=axis[k]*float(weight)/std::sqrt(scale[k]);
            }
            total+=weight;
            return true;
        };
        if(terrain){
            // Static level vertices use the view basis without a skin stream.
            if(!add(0,255))return false;
        }else if(!run){
            if(at>=128)return false;
            auto w=read(in,at++);
            if(w[2]==255){
                bone=w[0];
                run=w[3];
                if(!run || w[1]!=255)return false;
            }else{
                if(!add(w[0],w[1]) || !add(w[2],w[3]))return false;
                if(total<255){
                    if(at>=128)return false;
                    w=read(in,at++);
                    if(!add(w[0],w[1]) || (w[2]!=255 && !add(w[2],w[3])))return false;
                }
            }
        }
        if(run){
            if(!add(bone,255))return false;
            --run;
        }
        if(!world && !skin.project(xyz,[&](unsigned joint,unsigned row){
            return std::bit_cast<Point>(read(ram,joint*4+row));
        },clip))return false;
        auto dest=(read(in,2*count+2+i)[0]&0x7fff)/stride;
        if(dest>=limit || total!=255 || (!terrain && !(nativeFrame && source && normals) && !(clip[3]>0)))return false;
        if(world){
            float x=direction[0],y=direction[1],z=direction[3];
            float length=std::sqrt(x*x+y*y+z*z);
            if(!(length>0) || !std::isfinite(length))return false;
            float diffuse=(-.46f*x-.64f*y-.61f*z)/length;
            batch.light[dest]=unsigned(std::clamp(128.f+20.f*(diffuse-.52f),106.f,140.f));
        }
        if(sourcePoints)sourcePoints[dest]=vertex;
        if(normals)normals[dest]=direction;
        batch.clip[dest]=clip;
    }
    // Packed texture seams duplicate a vertex into another strip slot.
    auto copy=[&](unsigned a,unsigned b){
        a=(a&0x7fff)/stride;
        b=(b&0x7fff)/stride;
        if(a>=limit || b>=limit)return false;
        batch.light[b]=batch.light[a];
        if(sourcePoints)sourcePoints[b]=sourcePoints[a];
        if(normals)normals[b]=normals[a];
        batch.clip[b]=batch.clip[a];
        return true;
    };
    for(unsigned i=0;i<count;++i){
        auto q=read(in,2*count+2+i);
        if(q[1]!=q[2] && !copy(q[1],q[2]))return false;
    }
    if(at>=128)return false;
    // A full weight stream can carry one final rigid terminator.
    if(read(in,at)==Quad{0,255,255,255})++at;
    if(at>=128)return false;
    unsigned extra=read(in,at++)[0];
    if(extra>128-at)return false;
    for(unsigned i=0;i<extra;++i){
        auto q=read(in,at++);
        if(!copy(q[0],q[1]) || !copy(q[2],q[3]))return false;
    }
    if(world){
        if(at>=128)return false;
        auto header=read(in,at);
        unsigned slots=header[0]&32767;
        if(slots<3 || slots>=limit || header[2]!=(stride==3?0x413u:0x41f3u))return false;
        for(unsigned i=0;i<slots;++i)if(!batch.light[i])return false;
        batch.slots=slots;
    }
    batch.key=key;
    return key!=0;
}
inline void prepare(const unsigned char *ram,unsigned top,unsigned n){
    if(top!=256 && top!=635)return;
    Batch& batch=buffers[top==256];
    batch={};
    batch.ready=decode(batch,ram,top,n);
}

// Validate skinning without re-quantizing XY. RTA replays these vertices
// for a second depth-tested pass that does not go through prepare().
// Even one GS subpixel of drift changes interpolated depth inside a face.
inline bool project(const Batch &batch,const unsigned char *src,unsigned size,unsigned char *dest){
    auto header=read(src,0);
    unsigned count=header[0]&32767;
    if(!batch.ready || !count || count>63 || size!=1+count*4 ||
       header[0]!=(count|0x8000) || (header[1]&~0x01000000u)!=0x40ae4000 ||
       (header[2]!=0x41f3 && header[2]!=0x413f) || header[3])return false;
    for(unsigned i=0;i<count;++i){
        const auto &v=batch.clip[i];
        if(!(v[3]>0))return false;
        const auto xy=read(src,4+i*4);

        for(unsigned j=0;j<2;++j){
            float value=32768.f+16.f*(v[j]/v[3]);
            if(!(value>=0 && value<=65535) || std::abs(value-float(xy[j]&65535))>1.25f)return false;
        }
    }
    // Reserved GIF tag bits carry a local key through the existing queue.
    header[0]|=tag;
    header[3]=batch.key;
    std::memcpy(dest,header.data(),16);
    std::memcpy(dest+16,src+16,(size-1)*16);
    if(visual::flags()&visual::animation){
        // Store the native skinned distance in unused PACKED UV lanes.
        // The main pass can then recover 3D positions without 16-bit depth loss.
        for(unsigned i=0;i<count;++i){
            unsigned slot=4*i+(header[2]==0x41f3?1:2);
            auto uv=read(src,slot);
            uv[2]=0x534b494eu;
            uv[3]=std::bit_cast<unsigned>(batch.clip[i][3]/255.f);
            std::memcpy(dest+16*slot,uv.data(),16);
        }
    }
    return true;
}
// MSCAL 0x46 (terrain) and weighted 0x42 strips. Each source point
// scatters to a triplet of UV, RGBA and XYZF. Repeated strip slots
// along texture seams share the same position and normal.
constexpr unsigned terrainTag=0x52540000u;
inline thread_local bool terrain=false;
inline thread_local unsigned vertexLight=0;
struct Surface {
    Batch batch{};
    unsigned count=0;
    bool projected=false;
    bool decode(const unsigned char* ram,unsigned top,unsigned n,bool weighted){
        projected=weighted;
        if(!mesh::decode(batch,ram,top,n,weighted?0x210:0x230))return false;
        count=batch.slots;
        return true;
    }
    bool shade(const unsigned char* src,unsigned size,unsigned char* dest) const {
        auto header=read(src,0);
        if(!count || size!=1+3*count || header[0]!=(count|0x8000) ||
           (header[1]&~0x00200000u)!=0x308e4000 || header[2]!=0x413 || header[3])return false;
        std::memcpy(dest,src,size*16);
        header[0]|=terrainTag;
        std::memcpy(dest,header.data(),16);
        // The unused upper half of PACKED UV carries three light values
        // through the queue. No GS register, position or UV is changed.
        unsigned trio=0;
        for(unsigned i=0;i<count;++i){
            if(projected){
                const auto &v=batch.clip[i];
                auto xy=read(src,3+i*3);
                for(unsigned j=0;j<2;++j){
                    float value=32768.f+16.f*(v[j]/v[3]);
                    if(!(std::abs(value-float(xy[j]&65535))<=1.25f))return false;
                }
            }
            trio=(trio>>6)|((batch.light[i]-96)<<12);
            std::memcpy(dest+(1+i*3)*16+8,&trio,4);
        }
        return true;
    }
};
inline thread_local Surface surfaces[2];
inline bool active(){return visual::flags()&(visual::lighting|visual::meshes|visual::animation|visual::reflections|visual::dynamic);}
inline void begin(const unsigned char* ram,unsigned top,unsigned n,unsigned address){
    if(top!=256 && top!=635)return;
    auto &surface=surfaces[top==256];
    surface.count=0;
    buffers[top==256].ready=false;
    if(address==0x220 && enabled())prepare(ram,top,n);
    if((address==0x210 || address==0x230) && (visual::flags()&visual::lighting)){
        surface={};
        surface.decode(ram,top,n,address==0x210);
    }
}
inline const unsigned char* packet(const unsigned char *src,unsigned first,unsigned size){
    if(first!=384 && first!=763)return src;
    Batch &batch=buffers[first==763];
    alignas(16) static thread_local unsigned char copy[4096];
    auto &surface=surfaces[first==763];
    bool ok=surface.shade(src,size,copy) || project(batch,src,size,copy);
    surface.count=0;
    batch.ready=false;
    return ok?copy:src;
}
} // namespace ps2::mesh
