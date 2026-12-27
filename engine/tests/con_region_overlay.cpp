// Exercise the native disc reader across online, offline and RTA transitions.
#include "ps2/rta_campaign.hpp"
#include <cassert>
#include <fstream>
#include <filesystem>
#include <iterator>

using Bytes = std::vector<std::uint8_t>;
Bytes read(const std::filesystem::path& root, const char* name) {
    std::ifstream input(root/name,std::ios::binary);
    assert(input);
    if(std::string(name)=="faydark.bin")input.seekg(4);
    return Bytes(std::istreambuf_iterator<char>(input),{});
}

int main(int argc,char** argv) {
    assert(argc==3);
    ps2::campaign::Entry entry;
    entry.forestOffset=4096;
    entry.forest=read(argv[1],"faydark.bin");
    entry.onlineForest=read(argv[2],"faydark.bin");
    auto offset=entry.forestOffset+entry.forest.size()+4096;
    for(auto name:{"campaign-drundar.bin","campaign-fay2.bin","campaign-storm1.bin","campaign-swamp1.bin"}){
        auto& room=entry.rooms.emplace_back();
        room.offset=offset;
        room.archive=read(argv[1],name);
        room.onlineArchive=read(argv[2],name);
        offset+=room.archive.size()+4096;
    }
    for(int state:{0,1,2,0,2,1,0}){
        entry.onlineSimulation=state==2;
        entry.select(state!=0);
        auto check=[&](std::uint64_t start,const Bytes& local,const Bytes& online){
            assert(local!=online && local.size()==online.size());
            Bytes actual(local.size()+2,0xaa);
            for(size_t i=0;i<actual.size();i+=8191)
                entry.overlay(start-1+i,actual.data()+i,std::min<size_t>(8191,actual.size()-i));
            assert(actual.front()==0xaa && actual.back()==0xaa);
            if(!state)assert(std::all_of(actual.begin(),actual.end(),[](auto x){return x==0xaa;}));
            else {
                auto& expected=state==2?online:local;
                assert(std::equal(expected.begin(),expected.end(),actual.begin()+1));
            }
        };
        check(entry.forestOffset,entry.forest,entry.onlineForest);
        for(auto& room:entry.rooms)check(room.offset,room.archive,room.onlineArchive);
    }
}
