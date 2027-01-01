#pragma once
#include "ps2/disc.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <span>
#include <map>
#include <vector>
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
using Buffer=std::vector<std::uint8_t>;

// Same paired TEX/VIF directories used by the editor. All offsets are
// relative to the mounted edition. Never touch the live outfit or the bag.
struct Pair {
    unsigned sector,tex,mesh;
    Buffer read(bool model)const{
        unsigned count=model?mesh:tex;
        Buffer data(count*2048);
        if(!disc::read(sector+(model?tex:0),count,data.data()))data.clear();
        return data;
    }
};
struct Directory {
    std::map<std::string,std::map<unsigned,Pair>> groups;
    void load(std::string path){
        auto header=disc::find(path+".HDR"),bank=disc::find(path+".DAT");
        if(!header || !bank || header->size<4 || header->size>1024*1024)return;
        Buffer b((header->size+2047)/2048*2048);
        if(!disc::read(header->sector,unsigned(b.size()/2048),b.data()))return;
        b.resize(header->size);
        unsigned groupsCount=lmp::word(b,0);
        if(groupsCount>(b.size()-4)/12)return;
        for(unsigned i=0;i<groupsCount;i++){
            unsigned p=4+i*12,start=lmp::word(b,p),key=lmp::word(b,p+4),n=lmp::word(b,p+8);
            if(key>=b.size() || start>b.size() || n>(b.size()-start)/8 || n%2)continue;
            std::string name;
            while(key<b.size() && b[key] && name.size()<64)name+=char(std::tolower(b[key++]));
            if(key==b.size() || b[key] || name.empty())continue;
            auto& variants=groups[name];
            for(unsigned j=start;j<start+n*8;j+=16){
                unsigned a=lmp::word(b,j),t=lmp::word(b,j+4),c=lmp::word(b,j+8),m=lmp::word(b,j+12);
                unsigned tex=a>>16,mesh=c>>16;
                if((a&65535)!=(c&65535) || !tex || !mesh || tex>512 || mesh>512 ||
                   std::uint64_t(t)+tex!=m || std::uint64_t(m)+mesh>bank->size/2048)continue;
                variants.emplace(a&65535,Pair{bank->sector+t,tex,mesh});
            }
        }
    }
    const Pair* find(std::string name,bool armor)const{
        auto end=name.find_last_not_of("0123456789")+1;
        auto group=groups.find(name.substr(0,end));
        if(group==groups.end())return nullptr;
        auto suffix=name.substr(end);
        for(auto& [number,pair]:group->second){
            if(number==65535 || suffix.empty())return &pair;
            auto digits=std::to_string(number);
            if(armor ? std::to_string(number/10)==suffix :
               (name.starts_with("shield")?digits==suffix:digits.starts_with(suffix)))return &pair;
        }
        return nullptr;
    }
};

}
