#include "ps2/rta_keys.hpp"
#include "rta_glyphs.hpp"
#include <cassert>
#include <fstream>
#include <iterator>
#include <span>
#include <vector>

using namespace ps2;
using namespace ps2::prompts;

template<size_t N>
void check(const char* file,const glyphs::Edit (&edits)[N],unsigned marker,
           const unsigned char* colors,const unsigned sizes[][2]){
    std::ifstream in(file,std::ios::binary);
    std::vector<unsigned char> font(std::istreambuf_iterator<char>(in),{});
    const auto original=font;
    unsigned last=0,writes=0;
    auto draw=[&](bool xbox,bool keys){
        writes=0;
        render(edits,N,marker,colors,sizes,glyphs::letters,xbox,keys,last,
            [&](unsigned i){return font.at(i);},
            [&](unsigned i,unsigned char v){font.at(i)=v;++writes;});
    };
    const char* names[]={"E","RMB","LMB","SPC","LSH","Q","F","R","C","X"};
    for(unsigned i=0;i<10;i++)labels[i]=pack(names[i]);
    ++revision;
    draw(false,true);
    assert(writes==N);
    auto first=font;
    unsigned p=0;
    for(int k=0;k<10;++k){
        unsigned ink=0;
        for(unsigned j=0;j<sizes[k][0]*sizes[k][1];++j){
            auto c=font.at(edits[p++].offset);
            const int w=sizes[k][0],h=sizes[k][1],x=j%w,y=j/w;
            if(c==colors[5] || c==colors[7]){
                ++ink;
                assert(x>=3 && x<w-3 && y>=3 && y<h-3);
            }
        }
        assert(ink>0);
    }
    draw(true,true);
    assert(!writes);
    // Exercise the narrowest slot with a three-letter custom binding.
    for(auto& label:labels)label=pack("BSP");
    ++revision;
    draw(false,true);
    p=0;
    for(auto &size:std::span(sizes,10)){
        unsigned w=size[0],h=size[1],left=(w-11)/2;
        for(unsigned x=0;x<11;++x){
            bool ink=false;
            for(unsigned y=0;y<h;++y){
                auto c=font.at(edits[p+y*w+left+x].offset);
                ink|=c==colors[5] || c==colors[7];
            }
            assert(ink==(x%4!=3));
        }
        p+=w*h;
    }
    first=font;
    labels[0]=pack("T");
    ++revision;
    draw(true,true);
    assert(writes==N && first.at(edits[marker].offset)!=font.at(edits[marker].offset));
    draw(true,false);
    for(auto &e:edits)assert(font.at(e.offset)==e.xbox);
    draw(true,true);
    assert(writes==N);
    draw(false,false);
    assert(font==original);
    font.at(edits[0].offset)^=1;
    draw(false,true);
    assert(!writes);
}

int main(){
    Activity device;
    int axes[6]{};
    device.sample(1,0,axes);
    assert(keyboard);
    axes[0]=2000;
    device.sample(1,0,axes);
    assert(keyboard);
    axes[0]=22000;
    device.sample(1,0,axes);
    device.sample(1,0,axes);
    assert(!keyboard);
    device.sample(3,0,axes);
    assert(keyboard);
    device.sample(3,1,axes);
    assert(!keyboard);
    using namespace glyphs;
    check("med",med,medMarker,medColors,medSizes);
    check("small",small,smallMarker,smallColors,smallSizes);
}
