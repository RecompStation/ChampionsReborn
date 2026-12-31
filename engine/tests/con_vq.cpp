// ISO-free two-colour dictionary, one inline tile and one shared tile.
#include "champions/assets.hpp"
#include <cassert>
#include <sstream>
using namespace champions::assets;
using champions::Id;

int main(){
    std::vector<std::uint8_t> b(200);
    auto put=[&](unsigned at, Id n){
        for(int i=0;i<4;i++)b.at(at+i)=std::uint8_t(n>>(8*i));
    };
    put(0,1);
    put(64,32|(2<<16));
    put(80,128);
    put(128,144);
    put(144,2|(1<<16));
    put(148,0x800000ff);
    put(152,0x4000ff00);
    put(156,1);
    put(172,0xffffffff);
    put(176,0);
    put(192,0xffffffff);
    b[196]=0x60; // indices 0 1 / 1 0
    unsigned pos=132*8;
    auto emit=[&](Id n,int bits){
        while(bits--){
            b.at(pos/8)|=((n>>bits)&1)<<(7-pos%8);
            pos++;
        }
    };
    emit(5,6); // [0,2) x [0,1)
    unsigned shared=pos;
    emit(0,1);
    emit(1,1);
    emit(shared,24);
    emit(32,6); // end
    Texture image;
    image.vqTerrain(b,64);
    assert(image.width==32 && image.height==2);
    for(unsigned i=0;i<64;i++){
        Pixel expected=((i%2)^(i/32))?Pixel{0,255,0,128}:Pixel{255,0,0,255};
        assert(image.rgba[i]==expected);
    }
    // The same ID is reused within a bank, then addresses different
    // colours in the next bank. Keep both banks in a single CAQ.
    std::string page;
    auto append=[&](Id value){
        for(unsigned i=0;i<4;i++)page.push_back(char(value>>(8*i)));
    };
    append(0x31514143);append(0);append(2);
    for(unsigned bank=0;bank<2;bank++){
        put(148,bank?0x80ff0000:0x800000ff);
        append(Id(b.size()));
        page.append(reinterpret_cast<const char*>(b.data()),b.size());
        append(2);append(64);append(64);
    }
    auto start=page.size();
    for(Id material:{1u,3u}){
        append(3);append(material);append(1);
        for(unsigned i=0;i<3;i++){
            for(float value:{float(i),float(material),0.f,0.f,0.f,1.f,16.f,1.f})
                append(std::bit_cast<Id>(value));
            append(255u<<8);append(0);
        }
        page.append("\x00\x01\x02",3);
    }
    append(0);
    Asset baked,regular;
    std::istringstream terrain(page),embedded(page+"!");
    baked.loadTerrain(terrain);
    regular.load(embedded,true);
    assert(embedded.get()=='!');
    assert(baked.vertices.empty() && regular.vertices.size()==6);
    assert(baked.textures.size()==4);
    for(unsigned i=0;i<4;i++){
        assert(baked.textures[i].rgba==baked.textures[i^1].rgba);
        assert(baked.textures[i].rgba[0]==(i<2?Pixel{255,0,0,255}:Pixel{0,0,255,255}));
    }
    assert(baked.scene.indices==regular.scene.indices && baked.scene.indices.back()==5);
    assert(baked.bounds.hi.y==3 && baked.scene.meshes.at(1).bounds.lo.y==3);
    for(unsigned i=0;i<6;i++){
        auto& v=baked.scene.vertices.at(i);
        assert(v.u==.5f && v.v==.5f && v.color==regular.scene.vertices.at(i).color);
    }
    auto invalid=[&](std::string data){
        std::istringstream stream(data);
        try{baked.loadTerrain(stream);}
        catch(const std::runtime_error&){return;}
        assert(false);
    };
    invalid(page.substr(0,start+12+120+2)); // truncated index list
    auto bad=page;bad[start+12+120]=3;invalid(bad);
    bad=page;bad[start+12+33]=0;invalid(bad); // invalid weight sum
    bad=page;bad[start+12+3]=char(0x7f);bad[start+12+2]=char(0x80);invalid(bad);
    invalid(page+"!");
    auto reject=[&]{
        try{image.vqTerrain(b,64);}
        catch(const std::runtime_error&){return;}
        assert(false);
    };
    b[132]|=2; // a shared reference cannot point to another reference
    reject();
    b[132]&=~2;
    put(156,33);
    reject();
    put(156,1);
    b.resize(196);
    reject();
}
