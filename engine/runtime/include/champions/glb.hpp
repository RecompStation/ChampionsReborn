#pragma once
#include "scene.hpp"
#include <bit>
#include <filesystem>
#include <fstream>
#include <locale>
#include <sstream>

namespace champions {
// Self-contained glTF 2.0 for offline inspection. Texture IDs are bindings
// in this snapshot only. No game code or texture payloads are exported.
inline bool writeGlb(const Scene& s,const std::filesystem::path& file){
    static_assert(std::endian::native==std::endian::little && sizeof(Vertex)==24);
    if(!s.camera.valid() || s.vertices.empty() || s.indices.empty() || s.meshes.empty())return false;
    std::ostringstream j;
    j.imbue(std::locale::classic());
    j.precision(9);
    auto v=[&](Vec a){j<<a.x<<','<<a.y<<','<<a.z;};
    auto matrix=[&](const Transform& t){
        j<<R"("matrix":[)";
        v(t.x);j<<",0,";v(t.y);j<<",0,";v(t.z);j<<",0,";v(t.origin);j<<",1]";
    };
    auto camera=s.camera.pose;
    camera.y=camera.y*(-1);camera.z=camera.z*(-1);
    j<<R"({"asset":{"version":"2.0","generator":"Champions Reborn"},"scene":0,"scenes":[{"nodes":[0)"
     <<R"(],"extras":{"frame":)"<<s.frame<<R"(}}],"cameras":[{"type":"perspective","perspective":{"yfov":)"
     <<2*std::atan(1/s.camera.fy)<<R"(,"aspectRatio":)"<<s.camera.fy/s.camera.fx
     <<R"(,"znear":0.1}}],"nodes":[{"name":"World","rotation":[-0.707106781,0,0,0.707106781],"children":[1)";
    // Flatten resolved transforms under one world root. Preserve instancing.
    Id visible=1;
    Transform t;
    for(Id i=1;i<s.nodes.size();++i)if(s.resolve(i,t))j<<','<<++visible;
    j<<R"(]},{"camera":0,)";
    matrix(camera);j<<'}';
    for(Id i=1;i<s.nodes.size();++i){
        auto& n=s.nodes[i];
        if(!s.resolve(i,t))continue;
        j<<",{";matrix(t);
        if(n.mesh!=none)j<<R"(,"mesh":)"<<n.mesh;
        if(n.kind==Kind::player || n.kind==Kind::enemy || n.kind==Kind::pickup){
            j<<R"(,"name":")"<<(n.kind==Kind::player?"Player ":n.kind==Kind::enemy?"Enemy ":"Pickup ")<<n.slot
             <<R"(","extras":{"slot":)"<<n.slot;
            if(n.identity)j<<R"(,"identity":)"<<n.identity;
            if(n.model!=none)j<<R"(,"model":)"<<n.model;
            j<<'}';
        }
        j<<'}';
    }
    j<<R"(],"materials":[)";
    for(Id i=0;i<s.materials.size();++i){
        auto m=s.materials[i];
        if(i)j<<',';
        j<<R"({"doubleSided":true,"pbrMetallicRoughness":{"metallicFactor":0},"extras":{"texture":)"
         <<m.texture<<R"(,"width":)"<<m.width<<R"(,"height":)"<<m.height
         <<R"(,"cutout":)"<<(m.cutout?"true":"false")<<"}}";
    }
    j<<R"(],"meshes":[)";
    for(Id i=0;i<s.meshes.size();++i){
        if(i)j<<',';
        j<<R"({"extras":{"stripKey":)"<<s.meshes[i].source<<R"(,"placement":)"<<s.meshes[i].instance<<R"(,"equipment":)"<<s.meshes[i].equipment<<R"(},"primitives":[{"attributes":{"POSITION":0,"TEXCOORD_0":1,"COLOR_0":2},"indices":)"
         <<3+i<<R"(,"material":)"<<s.meshes[i].material<<"}]}";
    }
    Bounds bounds;
    for(auto& a:s.vertices)bounds.add(a.position);
    auto count=s.vertices.size();
    j<<R"(],"accessors":[{"bufferView":0,"componentType":5126,"type":"VEC3","count":)"<<count
     <<R"(,"min":[)";v(bounds.lo);j<<R"(],"max":[)";v(bounds.hi);
    j<<R"(]},{"bufferView":0,"byteOffset":12,"componentType":5126,"type":"VEC2","count":)"<<count
     <<R"(},{"bufferView":0,"byteOffset":20,"componentType":5121,"normalized":true,"type":"VEC4","count":)"<<count<<'}';
    for(auto& m:s.meshes)
        j<<R"(,{"bufferView":1,"byteOffset":)"<<4*m.first<<R"(,"componentType":5125,"type":"SCALAR","count":)"<<m.count<<'}';
    Id vb=sizeof(Vertex)*count,ib=4*s.indices.size();
    j<<R"(],"bufferViews":[{"buffer":0,"byteStride":24,"target":34962,"byteLength":)"<<vb
     <<R"(},{"buffer":0,"target":34963,"byteOffset":)"<<vb<<R"(,"byteLength":)"<<ib
     <<R"(}],"buffers":[{"byteLength":)"<<vb+ib<<"}]}";
    auto json=j.str();
    while(json.size()%4)json+=' ';
    Id n=Id(json.size());
    Id header[]={0x46546c67,2,28+n+vb+ib,n,0x4e4f534a},bin[]={vb+ib,0x004e4942};
    std::ofstream out(file,std::ios::binary);
    auto write=[&](const void* data,Id bytes){out.write(static_cast<const char*>(data),bytes);};
    write(header,sizeof header);write(json.data(),n);write(bin,sizeof bin);
    write(s.vertices.data(),vb);write(s.indices.data(),ib);
    out.close();
    return bool(out);
}
}
