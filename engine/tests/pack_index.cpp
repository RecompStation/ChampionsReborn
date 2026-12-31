// Standalone C++20. Pass an unused scratch file, then optional native.pack files.
#include "champions/content.hpp"
#include <cassert>
#include <iostream>

using namespace champions::content;

static void verify(const std::filesystem::path& path){
    std::ifstream input(path,std::ios::binary);
    char digest[32];
    Key offset;
    unsigned count;
    input.seekg(8);
    input.read(digest,32);
    input.read(reinterpret_cast<char*>(&offset),8);
    input.read(reinterpret_cast<char*>(&count),4);
    assert(input && count && count<=1500000);
    std::vector<Record> rows(count);
    input.seekg(offset);
    input.read(reinterpret_cast<char*>(rows.data()),count*sizeof(Record));
    assert(input);
    Library lib;
    for(bool clips:{false,true}){
        std::unordered_map<Key,Record> reference;
        for(auto& r:rows)if(!clips || (r.key>>56)==(motion>>56))reference.emplace(r.key,r);
        assert(lib.open(path,digest,clips));
        assert(lib.entries.size()==reference.size());
        for(auto& r:rows){
            auto it=reference.find(r.key);
            auto record=lib.find(r.key);
            if(it==reference.end())assert(!record);
            else assert(record && !std::memcmp(&it->second,record,sizeof(Record)));
        }
        for(auto key:{Key(0),Key(-1),model,terrain,texture,motion})
            assert((lib.find(key)!=nullptr)==reference.contains(key));
    }
    digest[0]^=1;
    assert(!lib.open(path,digest) && lib.entries.empty());
    std::cout<<"verified "<<count<<" records\n";
}

int main(int argc,char** argv){
    if(argc<2 || std::filesystem::exists(argv[1]))return 2;
    char digest[32]{};
    {
        Writer pack(argv[1],digest);
        for(unsigned i=0;i<16;++i)
            pack.add(terrain+(15-i),Blob{{std::uint8_t(15-i)}});
        pack.add(motion+1,Blob{{33}});
        pack.add(motion,Blob{{44}});
        // Two well-formed descriptors with the same key but different bytes.
        auto duplicate=pack.rows.front();
        duplicate.key=terrain;
        pack.rows.push_back(duplicate);
        pack.finish();
    }
    verify(argv[1]);
    Library lib;
    Blob b;
    assert(lib.open(argv[1],digest));
    lib.prefetch(terrain,16);
    lib.collect();
    assert(lib.ready.size()==16);
    for(unsigned i=0;i<16;++i)
        assert(lib.read(terrain+i,b) && b.bytes.size()==1 && b.bytes[0]==i);
    assert(lib.ready.empty() && lib.hits==16);
    assert(!lib.read(terrain+16,b) && lib.misses==1);
    assert(lib.open(argv[1],digest,true));
    assert(!lib.find(terrain) && lib.read(motion,b) && b.bytes[0]==44);
    for(int i=2;i<argc;++i)verify(argv[i]);
}
