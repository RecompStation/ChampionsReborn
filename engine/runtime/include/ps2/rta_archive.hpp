#pragma once
#include "ps2/disc.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <span>
namespace ps2::lmp {
using Bytes=std::span<const std::uint8_t>;
inline unsigned word(Bytes b,size_t offset){
    unsigned v=0;
    if(offset<=b.size() && b.size()-offset>=4)std::memcpy(&v,b.data()+offset,4);
    return v;
}
struct Archive {
    std::vector<std::uint8_t> data;
    explicit Archive(std::string name){
        if(name.empty())return;
        auto file=disc::find("BG/DATA/"+name+".LMP");
        if(!file || !file->size || file->size>8*1024*1024)return;
        unsigned n=(file->size+2047)/2048;
        data.resize(n*2048);
        if(!disc::read(file->sector,n,data.data()))data.clear();
        else data.resize(file->size);
    }
    Bytes get(std::string name)const{
        Bytes b=data;
        auto count=word(b,0);
        if(count>65536 || count*12+4>b.size())return {};
        for(unsigned i=4;i<count*12+4;i+=12){
            unsigned a=word(b,i),offset=word(b,i+4),size=word(b,i+8);
            if(a>=b.size() || b.size()-a<=name.size() || b[a+name.size()] ||
               offset>b.size() || size>b.size()-offset)continue;
            if(std::equal(name.begin(),name.end(),b.begin()+a,[](char x,unsigned char y){return x==std::tolower(y);}))
                return b.subspan(offset,size);
        }
        return {};
    }
};
}
