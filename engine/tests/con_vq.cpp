// ISO-free two-colour dictionary, one inline tile and one shared tile.
#include "champions/assets.hpp"
#include <cassert>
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
